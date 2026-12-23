// SPDX-License-Identifier: MIT

// The pipeline half of layout animation (element-transitions-v1.md section 3.7). The observer and
// the size tweens themselves are `layout_motion.cpp` and `layout_motion_size.cpp`; this is the one
// place that also paints a slide's first sample (which needs the pipeline's retained paint
// samples) and the one that marks the nodes a tween or a CSS layout overlay shapes layout dirty
// (which needs the pipeline's node lookup).

#include "node_lookup.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/frame_pipeline.hpp"

namespace tessera::ui::frame {

std::size_t FramePipeline::observe_layout_motion(Node& root, paint::StyleProvider& styles,
                                                 bool animate, bool size_animate) {
    const LayoutMotion::Result result =
        layout_motion_.observe(root, styles, *animations_, animate, size_animate);
    if (!layout_motion_.stopped().empty()) {
        // A snap stopped a running slide: its paint sample from the tick above must not outlive it.
        for (const NodeId id : layout_motion_.stopped()) {
            current_samples_.erase(id);
            previous_samples_.erase(id);
        }
        interpolated_valid_ = false;
    }
    if (result.started == 0 && result.size_started == 0) {
        return 0;
    }
    // A slide starts after this frame's tick, so the loop must run again for its first sample,
    // and this frame must already show it at the old position. A size tween is stepped by the
    // host's motion round, which needs the next frame as well.
    loop_->request_frame();
    if (interpolate_ && result.started != 0) {
        sample_zero_time(root);
    }
    return result.started;
}

bool FramePipeline::refresh_layout_animation_samples(Node& root) {
    if (!layout_motion_.overlays()) {
        return false;
    }
    // `collect_css` rotates its previous map; calling it a second time in one frame replaces the
    // tick's overlay with this (zero-time) one, which is exactly the same set of ids.
    motion_ids_.clear();
    layout_motion_.collect_css(current_animation_.samples, motion_ids_);
    mark_layout_motion_ids(root);
    return layout_motion_.shaping();
}

void FramePipeline::mark_layout_motion_ids(Node& root) {
    if (motion_ids_.empty()) {
        return;
    }
    detail::NodeLookup lookup(node_lookup_buffer_);
    detail::resolve_ids(root, lookup, motion_ids_, [](NodeId id) { return id; });
    for (const NodeId id : motion_ids_) {
        if (Node* const node = lookup.find(id)) {
            node->mark_dirty(Dirty::Layout | Dirty::Paint | Dirty::Render);
        }
    }
}

void FramePipeline::collect_layout_motion_css(Node& root) {
    if (!layout_motion_.overlays()) {
        return;
    }
    motion_ids_.clear();
    layout_motion_.collect_css(current_animation_.samples, motion_ids_);
    mark_layout_motion_ids(root);
}

void FramePipeline::mark_layout_motion_nodes(Node& root) {
    motion_ids_.clear();
    layout_motion_.shaped_ids(motion_ids_);
    mark_layout_motion_ids(root);
}

bool FramePipeline::advance_layout_motion(Node& root, double dt) {
    motion_ids_.clear();
    layout_motion_.advance(dt, motion_ids_);
    const bool any = !motion_ids_.empty();
    mark_layout_motion_ids(root);
    if (layout_motion_.size_active()) {
        loop_->request_frame();
    }
    return any;
}

} // namespace tessera::ui::frame
