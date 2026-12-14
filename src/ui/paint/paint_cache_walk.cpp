// SPDX-License-Identifier: MIT
//
// A per-node cache hit: replay the record, walk the children under the record's clip scope,
// then emit its pops in live order. Split out of paint_pass.cpp (issue #615).

#include "paint_cache_internal.hpp"
#include "paint_child_window.hpp"
#include "paint_overscroll.hpp"

namespace tessera::ui::paint::detail {

void replay_record_walk(const PaintRecord& record, PaintSink& sink, PaintStats& stats,
                        const ReplayWalk& walk, PaintChildWalk paint_child, void* context) {
    replay_paint_ops(record.ops, record.gradients(), record.shape_clips(), record.paths(), sink);
    const ClipScope child_clip = record_child_clip(walk.clip_scope, record);
    const ContentFrame content =
        open_content_frame(walk.node, walk.child_scope.content_world, walk.frame, sink, stats);
    if (paint_child != nullptr) {
        paint_child(walk.node, content.frame, walk.child_scope, child_clip, sink, stats, context);
    }
    close_content_frame(content, sink);
    if (record.pushed_clip) {
        sink.pop_clip();
    }
    if (record.pushed_shape_clip) {
        sink.pop_clip();
    }
    if (record.pushed_layer) {
        sink.pop_layer();
    }
    if (walk.open_frame) {
        sink.pop_transform();
    }
}

void walk_hit_children(const Node& parent, const Frame& child_frame, const PaintScope& child_scope,
                       const ClipScope& child_clip, PaintSink& sink, PaintStats& stats, void* raw) {
    auto& ctx = *static_cast<HitWalkContext*>(raw);
    paint_children(parent, ctx.context, ctx.pass, ctx.interpolated, ctx.painted_world, stats,
                   [&](const Node& child) {
                       paint_node_recursive(child, ctx.styles, sink, stats, ctx.context,
                                            child_frame, child_scope, child_clip, ctx.pass);
                   });
}

} // namespace tessera::ui::paint::detail
