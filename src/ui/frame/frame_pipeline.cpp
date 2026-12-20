// SPDX-License-Identifier: MIT

#include "node_lookup.hpp"
#include "paint_filter.hpp"
#include "paint_shadow.hpp"
#include "paint_text_shadow.hpp"
#include "painted_geometry.hpp"
#include "redraw_cull.hpp"
#include "style_diff.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/animation/loop_bridge.hpp"
#include "tessera/ui/animation/property_dirty.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style_apply/interaction_style_sync.hpp"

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
using detail::device_corners;
using detail::moved_less_than;
using detail::painted_world;
using detail::transformed_aabb;

// `interaction_style_thunk` and `kNoKeyframes` moved to frame_style_sync.cpp (issue #735, slice B);
// they are not needed here, and GCC rejects an unused file-local function under -Werror.

bool sample_has_reach(const PaintSample& sample) {
    const auto any = [](const auto& values) {
        return values && (values->box_shadow || values->text_shadow || values->filter);
    };
    return any(sample.paint) || any(sample.raw_paint);
}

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

bool FramePipeline::add_tick_host(frame::TickHost& host) {
    if (std::find(tick_hosts_.begin(), tick_hosts_.end(), &host) != tick_hosts_.end()) {
        return false;
    }
    tick_hosts_.push_back(&host);
    return true;
}

bool FramePipeline::remove_tick_host(const frame::TickHost& host) noexcept {
    const auto found =
        std::find_if(tick_hosts_.begin(), tick_hosts_.end(),
                     [&host](const frame::TickHost* candidate) { return candidate == &host; });
    if (found == tick_hosts_.end()) {
        return false;
    }
    tick_hosts_.erase(found);
    return true;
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
    // Scroll-driven entries derive their elapsed time from the root-scroller timelines, so the
    // metrics sync lands before the tick (issue #1721 slice 2): the offset the user just moved
    // to is this frame's sample, never last frame's.
    sync_scroll_timelines(root);
    // View-driven entries derive theirs from per-node subjects (issue #1721 slice 3): sync each
    // stored pair from current geometry in the same breath, so a moved scroller (or a reparented
    // subject) samples this frame, never last frame's.
    sync_view_timelines(root);
    // Retained scratch (Campaign Phase 2, P3): the CSS runtime ticks into the pipeline's own
    // result buffer and the springs merge into it, so a steady frame allocates nothing for its
    // animation samples. `result.animation` borrows that buffer (see frame_types.hpp); the
    // dirty-mark and paint-capture halves below read it directly.
    animation::tick_animations_into(*animations_, *loop_, current_animation_, dt);

    tick_springs(root, dt, current_animation_);
    result.animation = &current_animation_;

    // Content hosts advance after the animation/spring runtime so they share its dt,
    // and before dirty collection so any node they damage is part of this frame. The pipeline
    // pushes the runtime's reduced-motion flag every tick; a host dedupes it to its players.
    bool tick_host_awake = false;
    if (!tick_hosts_.empty()) {
        const bool reduced_motion = animations_ != nullptr && animations_->reduced_motion();
        for (frame::TickHost* host : tick_hosts_) {
            host->set_reduced_motion(reduced_motion);
            tick_host_awake = host->advance(dt) || tick_host_awake;
        }
        if (tick_host_awake && loop_ != nullptr) {
            loop_->request_frame();
        }
    }

    // Presence completion runs after the animation tick, at the tick boundary: an exit whose
    // animations just finished (or a no-animation transition) is retired before this frame's dirty
    // collection, so the removal and its reflow land in the same frame (ADR-139).
    if (scheduler_ != nullptr && scheduler_->tick_presence(dt, false)) {
        (void)scheduler_->flush();
    }
    // One lookup answers both halves of the animation stage (the dirty marks and the paint
    // samples), so a tick resolves its targets once, not once per half.
    detail::NodeLookup lookup(node_lookup_buffer_);
    if (!current_animation_.samples.empty()) {
        detail::resolve_samples(root, lookup, current_animation_.samples);
        for (const animation::AnimationSample& sample : current_animation_.samples) {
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
        for (const animation::AnimationSample& sample : current_animation_.samples) {
            Node* const target = lookup.find(sample.target);
            if (target == nullptr) {
                continue;
            }
            capture_paint_sample(current_samples_, *target, sample.declarations,
                                 sample.transform ? &*sample.transform : nullptr, sample.paint,
                                 sample.raw_paint);
        }
    }

    collect_layout_motion_css(root);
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
    if (deliver_animation_events(root) > 0 && !animations_->empty()) {
        loop_->request_frame();
    }
    return result;
}

bool FramePipeline::animation_affects_layout() const {
    for (const animation::AnimationSample& sample : current_animation_.samples) {
        for (const style::Declaration& declaration : sample.declarations) {
            if (animation::is_layout_property(declaration.property)) {
                return true;
            }
        }
    }
    return false;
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

bool FramePipeline::resolve_presence() {
    if (scheduler_ == nullptr) {
        return false;
    }
    if (!scheduler_->tick_presence(0.0, true)) {
        return false;
    }
    (void)scheduler_->flush();
    return true;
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
    // The damage stage bracket (Phase 1 production timers): covers the dirty collect, the scene
    // damage, the interpolated boxes and the dependency walks. It is the pipeline's own
    // bracket only; the host's style/layout bracket composes with it in the recorded sample.
    const FrameStageTimer damage_timer(stage_clock_);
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
        last_shadow_samples_.clear();
    } else {
        detail::NodeLookup lookup(node_lookup_buffer_);
        detail::resolve_ids(root, lookup, view.samples(),
                            [](const auto& entry) { return entry.first; });
        for (const auto& [node_id, sample] : view.samples()) {
            // An interpolated reach property (`box-shadow` since #1731; `text-shadow` and
            // `filter` since #1738) can paint past the authoritative style's synced outsets:
            // damage the union of this and the previous frame's sampled reach, so a growing halo
            // paints its new pixels and a shrinking one clears its old ones. The bounds already
            // carry the node's box; the reach grows them like `node_damage_rect` does.
            if (sample_has_reach(sample)) {
                Node* const found = lookup.find(node_id);
                if (found != nullptr && found->rendered()) {
                    const Node& node = *found;
                    style::ComputedStyle overlaid;
                    if (sample.raw_paint) {
                        if (sample.raw_paint->box_shadow) {
                            overlaid.set("box-shadow", *sample.raw_paint->box_shadow);
                        }
                        if (sample.raw_paint->text_shadow) {
                            overlaid.set("text-shadow", *sample.raw_paint->text_shadow);
                        }
                        if (sample.raw_paint->filter) {
                            overlaid.set("filter", *sample.raw_paint->filter);
                        }
                    }
                    if (sample.paint) {
                        overlaid.apply_paint_overlay(sample.paint);
                    }
                    const paint::detail::ShadowOutsets box_reach =
                        paint::detail::shadow_outsets(overlaid);
                    const paint::detail::TextShadowOutsets text_reach =
                        paint::detail::text_shadow_outsets(overlaid);
                    const paint::detail::ShadowOutsets halo_reach =
                        paint::detail::filter_outsets(overlaid, config_.glass);
                    const float reach_left = box_reach.left + text_reach.left + halo_reach.left;
                    const float reach_top = box_reach.top + text_reach.top + halo_reach.top;
                    const float reach_right = box_reach.right + text_reach.right + halo_reach.right;
                    const float reach_bottom =
                        box_reach.bottom + text_reach.bottom + halo_reach.bottom;
                    const Node::PaintOutsets& synced = node.paint_outsets();
                    const float left = std::max({reach_left, synced.left});
                    const float top = std::max({reach_top, synced.top});
                    const float right = std::max({reach_right, synced.right});
                    const float bottom = std::max({reach_bottom, synced.bottom});
                    const auto previous = last_shadow_samples_.find(node_id);
                    const float prev_left = previous != last_shadow_samples_.end()
                                                ? std::max(previous->second[0], left)
                                                : left;
                    const float prev_top = previous != last_shadow_samples_.end()
                                               ? std::max(previous->second[1], top)
                                               : top;
                    const float prev_right = previous != last_shadow_samples_.end()
                                                 ? std::max(previous->second[2], right)
                                                 : right;
                    const float prev_bottom = previous != last_shadow_samples_.end()
                                                  ? std::max(previous->second[3], bottom)
                                                  : bottom;
                    last_shadow_samples_[node_id] =
                        std::array<float, 4>{reach_left, reach_top, reach_right, reach_bottom};
                    const rhi::Mat3 world = painted_world(node, view);
                    const float scale = std::max({std::hypot(world.m[0], world.m[3]),
                                                  std::hypot(world.m[1], world.m[4]), 0.0f});
                    rhi::Rect rect = transformed_aabb(
                        world, rhi::Rect{0.0f, 0.0f, node.bounds().width, node.bounds().height});
                    rect.x -= prev_left * scale;
                    rect.y -= prev_top * scale;
                    rect.width += (prev_left + prev_right) * scale;
                    rect.height += (prev_top + prev_bottom) * scale;
                    if (rect.width > 0.0f && rect.height > 0.0f) {
                        damage_->add(rect, config_.damage_margin);
                    }
                }
            }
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
        std::erase_if(last_shadow_samples_, [&view](const auto& entry) {
            const auto sample = view.samples().find(entry.first);
            return sample == view.samples().end() || !sample_has_reach(sample->second);
        });
        result.damage.rects = damage_->rects().size();
        result.damage.full_redraw = damage_->full_redraw();
    }
    // Dependencies last: every damage source of the frame (dirty nodes, interpolated boxes) is in
    // the accumulator by now, so a glass node whose 3 sigma dependency region intersects any of it
    // gets its full box repainted (glass-v1 section 7), and so does a filtered node whose halo
    // does. The fused call walks the tree once (audit R3) but still applies filter, then blend,
    // then glass, so a filtered node's repaint stays a damage source for a backdrop blur above it
    // and a blended node's repaint does the same for the glass phase. A tree with none of the
    // three effects returns immediately.
    layout::DamageTracker::DependencyCounts dependency_counts;
    damage_tracker_->add_all_dependencies(root, *damage_, dependency_counts, config_.dpi_scale,
                                          config_.damage_margin);
    result.filter_dependencies = dependency_counts.filter;
    result.blend_dependencies = dependency_counts.blend;
    result.glass_dependencies = dependency_counts.glass;
    if (result.filter_dependencies > 0 || result.blend_dependencies > 0 ||
        result.glass_dependencies > 0) {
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
    result.damage_ms = damage_timer.elapsed_ms();
    result.should_render = !result.redraw_plan.scissors.empty();
    if (!dirty_->empty() && !(result.should_render && result.full_redraw)) {
        ++retain_epoch_;
    }
    frame_due_ = result.should_render;
    return result;
}

} // namespace tessera::ui::frame
