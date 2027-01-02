// SPDX-License-Identifier: MIT
//
// The damage of what a paint view draws away from the tick's boxes (`finish_frame`): the sampled
// reach of shadows and filters, and the subtrees a sampled transform moves. Split out of
// frame_pipeline.cpp, which is at its size limit.

#include "node_lookup.hpp"
#include "paint_filter.hpp"
#include "paint_shadow.hpp"
#include "paint_text_shadow.hpp"
#include "painted_geometry.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace tessera::ui::frame {
namespace {

namespace rhi = tessera::rendering::rhi;
using detail::device_corners;
using detail::moved_less_than;
using detail::painted_extent;
using detail::painted_world;
using detail::transformed_aabb;

bool sample_has_reach(const PaintSample& sample) {
    const auto any = [](const auto& values) {
        return values && (values->box_shadow || values->text_shadow || values->filter);
    };
    return any(sample.paint) || any(sample.raw_paint);
}

} // namespace

void FramePipeline::add_interpolation_damage(Node& root, FrameRender& result) {
    // Damage so far is derived from the authoritative tick boxes. A view paints a sampled node
    // elsewhere: between the ticks, or at a value style never resolves (an animation over a static
    // transform). A partial redraw needs both where that subtree is painted now and where it was
    // painted last, or it leaves stale pixels.
    const InterpolationPaintView view = interpolation_view();
    const auto add_motion_rect = [this](const rhi::Rect& rect) {
        if (rect.width > 0.0f && rect.height > 0.0f) {
            damage_->add(rect, config_.damage_margin);
        }
    };
    const auto moving = [&view](NodeId node) {
        const auto found = view.samples().find(node);
        return found != view.samples().end() && found->second.transform;
    };
    // A node that stops being transform-sampled is painted from its tick transform from now on:
    // the old interpolated box and the tick box both changed.
    if (std::any_of(last_damaged_motion_.begin(), last_damaged_motion_.end(),
                    [&moving](const auto& entry) { return !moving(entry.first); })) {
        detail::NodeLookup lookup(node_lookup_buffer_);
        detail::resolve_ids(root, lookup, last_damaged_motion_,
                            [](const auto& entry) { return entry.first; });
        std::erase_if(last_damaged_motion_, [&](const auto& entry) {
            if (moving(entry.first)) {
                return false;
            }
            const Node* const node = lookup.find(entry.first);
            const bool rendered = node != nullptr && node->rendered();
            if (rendered) {
                // Ending where it was last painted leaves nothing stale.
                const rhi::Rect local_box{0.0f, 0.0f, node->bounds().width, node->bounds().height};
                if (moved_less_than(
                        device_corners(painted_world(*node, view), local_box, config_.dpi_scale),
                        entry.second.corners, std::max(config_.interpolation_epsilon_px, 0.001f))) {
                    return true;
                }
                add_motion_rect(painted_extent(*node, view));
            }
            add_motion_rect(entry.second.rect);
            return true;
        });
    }
    if (view.empty()) {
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
            if (found == nullptr || !found->rendered()) {
                continue;
            }
            const Node& node = *found;
            const rhi::Mat3 world = painted_world(node, view);
            const rhi::Rect local_box{0.0f, 0.0f, node.bounds().width, node.bounds().height};
            const std::array<float, 8> corners =
                device_corners(world, local_box, config_.dpi_scale);
            const auto last = last_damaged_motion_.find(node_id);
            const bool seen = last != last_damaged_motion_.end();
            if (seen && config_.interpolation_epsilon_px > 0.0f &&
                moved_less_than(corners, last->second.corners, config_.interpolation_epsilon_px)) {
                ++result.interpolation_suppressed;
                continue;
            }
            const rhi::Rect rect = painted_extent(node, view);
            if (seen) {
                add_motion_rect(last->second.rect);
            }
            add_motion_rect(rect);
            last_damaged_motion_[node_id] = DamagedMotion{corners, rect};
        }
        std::erase_if(last_shadow_samples_, [&view](const auto& entry) {
            const auto sample = view.samples().find(entry.first);
            return sample == view.samples().end() || !sample_has_reach(sample->second);
        });
    }
    result.damage.rects = damage_->rects().size();
    result.damage.full_redraw = damage_->full_redraw();
}

void FramePipeline::capture_sample(const Node& target, const animation::AnimationSample& sample) {
    const bool transforms =
        std::any_of(sample.declarations.begin(), sample.declarations.end(), [](const auto& entry) {
            const style::PropertyId id = style::property_id(entry.property);
            return id == style::PropertyId::Transform || id == style::PropertyId::TransformOrigin ||
                   id == style::PropertyId::Translate || id == style::PropertyId::Rotate ||
                   id == style::PropertyId::Scale;
        });
    TransformBasis* basis = nullptr;
    if (transforms) {
        // Every sample of one node in one tick composes into the same values; the entry is kept,
        // so a steady animation allocates nothing.
        auto& [stamp, live] = live_bases_[target.id()];
        if (stamp != sample_stamp_) {
            stamp = sample_stamp_;
            const auto fixed = transform_bases_.find(target.id());
            live = fixed != transform_bases_.end() ? fixed->second : TransformBasis{};
        }
        basis = &live;
    }
    capture_paint_sample(current_samples_, target, sample.declarations,
                         sample.transform ? &*sample.transform : nullptr, sample.paint,
                         sample.raw_paint, basis, &sample.individual);
}

} // namespace tessera::ui::frame
