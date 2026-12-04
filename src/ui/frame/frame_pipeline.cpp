// SPDX-License-Identifier: MIT

#include "node_lookup.hpp"
#include "redraw_cull.hpp"
#include "style_diff.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/animation/loop_bridge.hpp"
#include "tessera/ui/animation/property_dirty.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/interaction_style.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

namespace tessera::ui::frame {
namespace {

namespace rhi = tessera::rendering::rhi;

// `interaction_style_thunk` and `kNoKeyframes` moved to frame_style_sync.cpp with the sync half of
// the pipeline (issue #735, slice B). They are not needed here, and GCC rejects an unused
// file-local function under -Werror.

rendering::RedrawPlan normalized_plan(rendering::RedrawPlan plan, rendering::rhi::Extent2D target,
                                      const rendering::RedrawPolicy& policy) {
    if (!rendering::should_full_redraw(plan, target, policy)) {
        return plan;
    }
    plan.full_redraw = true;
    plan.scissors.clear();
    if (target.width > 0 && target.height > 0) {
        plan.scissors.push_back(rendering::rhi::Scissor{0, 0, target.width, target.height});
    }
    return plan;
}

// The axis-aligned box a matrix maps `rect` onto (the same rule Node::world_bounds uses).
rhi::Rect transformed_aabb(const rhi::Mat3& matrix, const rhi::Rect& rect) {
    const float xs[4] = {rect.x, rect.right(), rect.right(), rect.x};
    const float ys[4] = {rect.y, rect.y, rect.bottom(), rect.bottom()};
    float min_x = std::numeric_limits<float>::max();
    float min_y = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::lowest();
    float max_y = std::numeric_limits<float>::lowest();
    for (int index = 0; index < 4; ++index) {
        float x = 0.0f;
        float y = 0.0f;
        matrix.transform_point(xs[index], ys[index], x, y);
        min_x = std::min(min_x, x);
        min_y = std::min(min_y, y);
        max_x = std::max(max_x, x);
        max_y = std::max(max_y, y);
    }
    return rhi::Rect{min_x, min_y, max_x - min_x, max_y - min_y};
}

// Device-pixel corners of `rect` under `matrix`, in a fixed order, for distance comparison.
std::array<float, 8> device_corners(const rhi::Mat3& matrix, const rhi::Rect& rect, float scale) {
    const float xs[4] = {rect.x, rect.right(), rect.right(), rect.x};
    const float ys[4] = {rect.y, rect.y, rect.bottom(), rect.bottom()};
    std::array<float, 8> corners{};
    for (std::size_t index = 0; index < 4; ++index) {
        matrix.transform_point(xs[index], ys[index], corners[index * 2], corners[index * 2 + 1]);
        corners[index * 2] *= scale;
        corners[index * 2 + 1] *= scale;
    }
    return corners;
}

bool moved_less_than(const std::array<float, 8>& a, const std::array<float, 8>& b, float limit) {
    for (std::size_t index = 0; index < 8; ++index) {
        if (std::abs(a[index] - b[index]) >= limit) {
            return false;
        }
    }
    return true;
}

// The matrix `node` paints with under `view`, composed exactly like the paint pass composes it:
// painted_world(n) = painted_world(parent) * translation(-parent_scroll) *
//                    translation(bounds.xy) * local(n). Kept here so damage can cover the
//                    interpolated box; paint_pass.cpp composes the same formula incrementally.
rhi::Mat3 painted_world(const Node& node, const paint::PaintView& view) {
    const std::optional<rhi::Mat3> own = view.local_transform(node.id());
    rhi::Mat3 world =
        rhi::Mat3::translation(node.bounds().x, node.bounds().y) * own.value_or(node.transform());
    bool overridden = own.has_value();
    for (const Node* parent = node.parent(); parent != nullptr; parent = parent->parent()) {
        const std::optional<rhi::Mat3> local = view.local_transform(parent->id());
        overridden = overridden || local.has_value();
        world = rhi::Mat3::translation(parent->bounds().x, parent->bounds().y) *
                local.value_or(parent->transform()) *
                rhi::Mat3::translation(-parent->scroll_x(), -parent->scroll_y()) * world;
    }
    return overridden ? world : node.world_transform();
}

} // namespace

FramePipeline::FramePipeline(animation::AnimationRuntime& animations, runtime::RuntimeLoop& loop,
                             layout::DamageTracker& damage_tracker,
                             rendering::DamageAccumulator& damage, DirtyPass& dirty,
                             FramePipelineConfig config)
    : animations_(&animations),
      loop_(&loop),
      damage_tracker_(&damage_tracker),
      damage_(&damage),
      dirty_(&dirty),
      config_(config),
      layer_promotion_(config.layer_promotion) {
    subtree_cache_.set_config({512, config_.draw_list_cache_bytes});
    if (!std::isfinite(config_.dpi_scale) || config_.dpi_scale <= 0.0f) {
        throw std::invalid_argument("frame pipeline dpi scale must be finite and positive");
    }
    if (!std::isfinite(config_.damage_margin) || config_.damage_margin < 0.0f) {
        throw std::invalid_argument("frame pipeline damage margin must be finite and non-negative");
    }
    if (!std::isfinite(config_.interpolation_epsilon_px) ||
        config_.interpolation_epsilon_px < 0.0f) {
        throw std::invalid_argument(
            "frame pipeline interpolation epsilon must be finite and non-negative");
    }
}

void FramePipeline::set_update_scheduler(UpdateScheduler* scheduler) {
    if (scheduler_ != nullptr) {
        scheduler_->set_wake(nullptr, nullptr);
    }
    scheduler_ = scheduler;
    if (scheduler_ != nullptr) {
        scheduler_->set_wake(
            [](void* context) { static_cast<runtime::RuntimeLoop*>(context)->request_frame(); },
            loop_);
    }
}

FrameTick FramePipeline::tick(Node& root, double dt) {
    return tick_impl(root, dt, 0.0, false);
}

FrameTick FramePipeline::tick(Node& root, double dt, double alpha) {
    return tick_impl(root, dt, alpha, true);
}

FrameTick FramePipeline::tick_impl(Node& root, double dt, double alpha, bool interpolate) {
    alpha_ = std::isfinite(alpha) ? std::clamp(alpha, 0.0, 1.0) : 0.0;
    interpolated_valid_ =
        false; // the cached blend is per tick (samples and alpha both change here)
    interpolate_ = interpolate && config_.interpolation;
    damage_->clear();
    // A new frame invalidates the previous frame's render decision; only finish_frame() can make a
    // frame due again.
    frame_due_ = false;

    // Scheduled component updates land before animation, style and layout, so a state change made
    // since the last tick is part of this frame (an effect or animation they start ticks now).
    if (scheduler_ != nullptr) {
        (void)scheduler_->tick(dt);
        (void)scheduler_->flush();
    }

    FrameTick result;
    result.animation = animation::tick_animations(*animations_, *loop_, dt);

    tick_springs(root, dt, result.animation);
    // One lookup answers both halves of the animation stage (the dirty marks and the paint
    // samples), so a tick resolves its targets once, not once per half.
    detail::NodeLookup lookup(node_lookup_buffer_);
    if (!result.animation.samples.empty()) {
        detail::resolve_samples(root, lookup, result.animation.samples);
        for (const animation::AnimationSample& sample : result.animation.samples) {
            Node* const target = lookup.find(sample.target);
            if (target == nullptr) {
                continue;
            }
            if (sample.held) {
                continue; // a held fill-forwards value: nothing changed (issue #200)
            }
            const Dirty dirty = animation::dirty_for_declarations(sample.declarations);
            if (dirty != Dirty::Clean) {
                target->mark_dirty(dirty);
            }
            // `opacity` composites the whole subtree (paint-pass.md section 14.1): a faded parent
            // changes its children's pixels, so they must repaint and their damage must be
            // reported, not just the animated node's own box.
            if (animation::declarations_dirty_paint_subtree(sample.declarations)) {
                target->mark_subtree_dirty(Dirty::Paint | Dirty::Render);
            }
        }
    }

    // Rotate the paint-only tick samples. Only declarations paint reads are captured (transform,
    // opacity, colors); layout and text properties stay discrete in the style/layout path, so this
    // never requests layout work and never moves a box.
    // swap, not move-assign: the moved-from map would drop its bucket array and the next capture
    // would allocate a fresh one every frame (#701).
    previous_samples_.swap(current_samples_);
    current_samples_.clear();
    if (interpolate_) {
        for (const animation::AnimationSample& sample : result.animation.samples) {
            Node* const target = lookup.find(sample.target);
            if (target == nullptr) {
                continue;
            }
            capture_paint_sample(current_samples_, *target, sample.declarations);
        }
    }

    dirty_->collect(root, Dirty::All);
    for (const DirtyNode& entry : dirty_->nodes()) {
        result.needs_style = result.needs_style || has_flag(entry.flags, Dirty::Style);
        result.needs_layout = result.needs_layout || has_flag(entry.flags, Dirty::Layout);
    }
    if (dirty_->overflowed()) {
        result.needs_style = true;
        result.needs_layout = true;
    }

    // Completion events go out after this frame's state is settled and outside the animation tick,
    // so a listener may start new animations; wake the loop so they get their first tick.
    if (animations_->dispatch_events() > 0 && !animations_->empty()) {
        loop_->request_frame();
    }
    return result;
}

void FramePipeline::tick_springs(Node& root, double dt, animation::AnimationTickResult& into) {
    springs_.set_reduced_motion(animations_->reduced_motion());
    if (springs_.empty()) {
        return;
    }
    const std::vector<std::uint64_t> targets = springs_.targets();
    detail::NodeLookup lookup(node_lookup_buffer_);
    detail::resolve_ids(root, lookup, targets, [](std::uint64_t target) { return target; });
    for (const std::uint64_t target : targets) {
        if (lookup.find(target) == nullptr) {
            springs_.stop_target(target);
        }
    }
    animation::AnimationTickResult sprung = springs_.tick(dt);
    for (animation::AnimationSample& sample : sprung.samples) {
        into.samples.push_back(std::move(sample));
    }
    into.finished.insert(into.finished.end(), sprung.finished.begin(), sprung.finished.end());
    into.dirty = into.dirty | sprung.dirty;
    into.keep_awake = into.keep_awake || sprung.keep_awake;
    if (sprung.keep_awake || !sprung.finished.empty()) {
        loop_->request_frame();
    }
}

InterpolationPaintView FramePipeline::interpolation_view() const {
    if (!interpolate_ || current_samples_.empty()) {
        return {};
    }
    if (!interpolated_valid_) {
        interpolate_paint_samples_into(interpolated_samples_, previous_samples_, current_samples_,
                                       alpha_);
        interpolated_valid_ = true;
    }
    return InterpolationPaintView(&interpolated_samples_);
}

void FramePipeline::invalidate_paint_cache() {
    // A style/tree generation change can restyle nodes whose own dirty flags stay Clean (inherited
    // values, ancestor/sibling selectors, a restyled root, a rebuilt selector tree). The cache key
    // deliberately cannot see a computed style, so the whole generation goes; re-recording is the
    // only way to guarantee the next frame is byte-identical to an uncached paint.
    paint_cache_.invalidate();
    subtree_cache_.clear();
    ++retain_epoch_;
    perf::bump(perf::Counter::PaintCacheInvalidate);
    // `background_layers_` is deliberately NOT reset here: it is keyed by style identity, and a
    // restyle hands the node a new entries block, so it can never serve a pre-restyle parse. The
    // entries it still holds for retired identities are bounded by the cache's own LRU budget.
}

void FramePipeline::invalidate_paint_cache_under(std::span<const Node* const> roots) {
    const auto drop_subtree = [this](const Node& node, const auto& self) -> void {
        paint_cache_.erase(node.id());
        subtree_cache_.erase(node.id());
        for (const auto& child : node.live_children()) {
            self(*child, self);
        }
    };
    for (const Node* root : roots) {
        if (root == nullptr) {
            continue;
        }
        drop_subtree(*root, drop_subtree);
        // A retained draw list of an ancestor replays the restyled nodes' old ops.
        for (const Node* up = root->parent(); up != nullptr; up = up->parent()) {
            subtree_cache_.erase(up->id());
        }
    }
    ++retain_epoch_;
    perf::bump(perf::Counter::PaintCacheNarrowInvalidate);
}

paint::SubtreePaintCacheStats FramePipeline::subtree_cache_stats() const {
    return subtree_cache_.stats();
}

paint::LayerPromotionStats FramePipeline::layer_promotion_stats() const {
    return layer_promotion_.stats();
}

const paint::PaintCacheStats& FramePipeline::paint_cache_stats() const {
    paint_cache_stats_snapshot_ = paint_cache_.stats();
    return paint_cache_stats_snapshot_;
}

FrameRender FramePipeline::finish_frame(Node& root) {
    FrameRender result;
    dirty_->collect(root, Dirty::Paint | Dirty::Render);
    result.damage = damage_tracker_->add_scene_damage(*dirty_, *damage_, config_.dpi_scale,
                                                      config_.damage_margin);
    // Damage above is derived from the authoritative tick bounds. An interpolated frame paints
    // between the two ticks, which can fall outside both of them (a box moving more than its own
    // width per tick, a rotation whose intermediate AABB is wider than either endpoint). Add each
    // transform-sampled node's painted box so a partial redraw cannot leave stale pixels behind.
    const InterpolationPaintView view = interpolation_view();
    if (view.empty()) {
        last_damaged_corners_.clear();
    } else {
        detail::NodeLookup lookup(node_lookup_buffer_);
        detail::resolve_ids(root, lookup, view.samples(),
                            [](const auto& entry) { return entry.first; });
        for (const auto& [node_id, sample] : view.samples()) {
            if (!sample.transform) {
                continue;
            }
            Node* const found = lookup.find(node_id);
            if (found == nullptr) {
                continue;
            }
            const Node& node = *found;
            if (!node.rendered()) {
                continue;
            }
            const rhi::Mat3 world = painted_world(node, view);
            const rhi::Rect local_box{0.0f, 0.0f, node.bounds().width, node.bounds().height};
            const std::array<float, 8> corners =
                device_corners(world, local_box, config_.dpi_scale);
            const auto last = last_damaged_corners_.find(node_id);
            if (last != last_damaged_corners_.end() && config_.interpolation_epsilon_px > 0.0f &&
                moved_less_than(corners, last->second, config_.interpolation_epsilon_px)) {
                ++result.interpolation_suppressed;
                continue;
            }
            last_damaged_corners_[node_id] = corners;
            rhi::Rect rect = transformed_aabb(
                world, rhi::Rect{0.0f, 0.0f, node.bounds().width, node.bounds().height});
            // Box-shadow reach is box-local: scale it like node_damage_rect does.
            const Node::PaintOutsets& outsets = node.paint_outsets();
            const float scale = std::max(
                {std::hypot(world.m[0], world.m[3]), std::hypot(world.m[1], world.m[4]), 0.0f});
            rect.x -= outsets.left * scale;
            rect.y -= outsets.top * scale;
            rect.width += (outsets.left + outsets.right) * scale;
            rect.height += (outsets.top + outsets.bottom) * scale;
            if (rect.width > 0.0f && rect.height > 0.0f) {
                damage_->add(rect, config_.damage_margin);
            }
        }
        // A node that stops being transform-sampled is painted from its tick transform from now on,
        // so its old interpolated position is no longer what is on screen.
        std::erase_if(last_damaged_corners_, [&view](const auto& entry) {
            const auto sample = view.samples().find(entry.first);
            return sample == view.samples().end() || !sample->second.transform;
        });
        result.damage.rects = damage_->rects().size();
        result.damage.full_redraw = damage_->full_redraw();
    }
    // Dependencies last: every damage source of the frame (dirty nodes, interpolated boxes) is in
    // the accumulator by now, so a glass node whose 3 sigma dependency region intersects any of it
    // gets its full box repainted (glass-v1 section 7), and so does a filtered node whose halo
    // does. Filters go first because their repaint is a damage source for a backdrop blur above
    // them. A tree with neither returns immediately.
    result.filter_dependencies = damage_tracker_->add_filter_dependencies(
        root, *damage_, config_.dpi_scale, config_.damage_margin);
    result.glass_dependencies = damage_tracker_->add_glass_dependencies(
        root, *damage_, config_.dpi_scale, config_.damage_margin);
    if (result.filter_dependencies > 0 || result.glass_dependencies > 0) {
        result.damage.rects = damage_->rects().size();
        result.damage.full_redraw = damage_->full_redraw();
    }
    result.redraw_plan = normalized_plan(rendering::make_redraw_plan(*damage_), damage_->target(),
                                         config_.redraw_policy);
    // The damage pass already latches a full redraw on a dirty-pass overflow; keep the decision
    // here as well so a future plan source cannot silently under-damage a truncated frame.
    if (result.damage.overflowed && !result.redraw_plan.full_redraw) {
        result.redraw_plan.full_redraw = true;
        result.redraw_plan.scissors.clear();
        const rendering::rhi::Extent2D target = damage_->target();
        if (target.width > 0 && target.height > 0) {
            result.redraw_plan.scissors.push_back(
                rendering::rhi::Scissor{0, 0, target.width, target.height});
        }
    }
    result.full_redraw = result.redraw_plan.full_redraw;
    result.should_render = !result.redraw_plan.scissors.empty();
    if (!dirty_->empty() && !(result.should_render && result.full_redraw)) {
        ++retain_epoch_;
    }
    frame_due_ = result.should_render;
    return result;
}

FramePaint FramePipeline::paint_frame(const Node& root, paint::StyleProvider& styles,
                                      paint::PaintSink& sink, bool force) const {
    FramePaint result;
    if (!frame_due_ && !force) {
        return result;
    }
    const InterpolationPaintView view = interpolation_view();
    if (!view.empty()) {
        ++retain_epoch_; // a view paints without the cache, so it cannot drop a retained layer
    }
    paint::PaintContext context;
    context.reduce_effects = reduce_effects_;
    context.high_contrast = high_contrast_;
    context.glass = config_.glass;
    context.node_hook = node_hook_;
    // The parse cache is cheap and always on: an entry is per style identity, so it is bounded by
    // the number of distinct `background-image` values in the tree, and turning it off would put
    // the per-frame re-parse back on the hot path.
    context.background_layers = &background_layers_;
    if (config_.paint_cache) {
        context.paint_cache = &paint_cache_;
        context.subtree_cache = &subtree_cache_;
        context.retain_layers = config_.retain_layers;
        context.retain_epoch = retain_epoch_;
        context.layer_promotion = config_.promote_layers ? &layer_promotion_ : nullptr;
    }
    if (!view.empty()) {
        context.view = &view;
    }
    result.stats = paint::paint_scene(root, styles, sink, context);
    result.painted = true;
    return result;
}

FramePaint FramePipeline::paint_frame(const Node& root, paint::StyleProvider& styles,
                                      paint::PaintSink& sink, const rendering::RedrawPlan& plan,
                                      bool force) const {
    FramePaint result;
    if (!frame_due_ && !force) {
        return result;
    }
    const InterpolationPaintView view = interpolation_view();
    if (!view.empty()) {
        ++retain_epoch_; // a view paints without the cache, so it cannot drop a retained layer
    }
    paint::PaintContext context;
    context.reduce_effects = reduce_effects_;
    context.high_contrast = high_contrast_;
    context.glass = config_.glass;
    context.node_hook = node_hook_;
    context.background_layers = &background_layers_;
    if (config_.paint_cache) {
        context.paint_cache = &paint_cache_;
        context.subtree_cache = &subtree_cache_;
        // Only a full repaint records and replays lists: a partial one culls to the damage box,
        // which differs every frame, so a list keyed on it would never hit (issue #476). It still
        // drops the lists of the dirty subtrees it visits.
        context.retain_draw_list = plan.full_redraw;
        context.retain_layers = config_.retain_layers && plan.full_redraw;
        context.retain_epoch = retain_epoch_;
        context.layer_promotion = config_.promote_layers ? &layer_promotion_ : nullptr;
    }
    if (!view.empty()) {
        context.view = &view;
    }
    if (config_.cull_paint) {
        // The painted region is the plan's scissors; anything that cannot touch it is skipped
        // (issue #487). A full-redraw plan culls to the whole target (issue #257), so off-screen
        // nodes are skipped on a full repaint too; its sink stays unclipped.
        context.cull = detail::plan_cull_rect(plan, config_.dpi_scale);
    }
    if (plan.full_redraw) {
        result.stats = paint::paint_scene(root, styles, sink, context);
        result.painted = true;
        return result;
    }
    if (plan.scissors.empty()) {
        return result;
    }
    ++retain_epoch_; // a partial repaint cannot reach a layer's sink, see retain_epoch_
    paint::ClippedPaintSink clipped(sink, plan.scissors);
    result.stats = paint::paint_scene(root, styles, clipped, context);
    result.painted = true;
    return result;
}

} // namespace tessera::ui::frame
