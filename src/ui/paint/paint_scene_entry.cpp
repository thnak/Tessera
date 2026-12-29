// SPDX-License-Identifier: MIT
//
// The public paint entry points (split out of `paint_pass.cpp`, which is at its source-size
// budget): the recursive-walk wrapper the detail namespace exposes and `paint_scene`, the one
// call every host makes per frame.

#include "paint_cache_internal.hpp"
#include "paint_canvas.hpp"
#include "paint_frame.hpp"
#include "paint_scene_depth.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/perf_counters.hpp"

namespace tessera::ui::paint {

// The transformed-frame geometry lives in `paint_frame.hpp`; entry points use it by name
// (as paint_pass.cpp does).
using namespace detail;

namespace detail {
void paint_node_recursive(const Node& node, StyleProvider& styles, PaintSink& sink,
                          PaintStats& stats, const PaintContext& context, Frame frame,
                          const PaintScope& scope, const ClipScope& clip_scope,
                          const PassState& pass) {
    paint_node_recursive_impl(node, styles, sink, stats, context, frame, scope, clip_scope, pass);
}
} // namespace detail

PaintStats paint_scene(const Node& root, StyleProvider& styles, PaintSink& sink,
                       const PaintContext& context) {
    check_scene_depth(root);
    PaintStats stats;
    PaintContext effective_context = context;
    if (effective_context.styles == nullptr) {
        effective_context.styles = &styles;
    }
    const detail::PassState pass = detail::make_pass_state(context);
    if (context.canvas.has_value() && root.rendered()) {
        const rhi::Rect rect = detail::paint_rect(root, Frame{}, false, root.world_transform());
        if (rect.width > 0.0f && rect.height > 0.0f) {
            sink.fill_rect(rect, *context.canvas);
            ++stats.backgrounds;
        }
    }
    if (context.canvas_image) {
        detail::paint_canvas_image(root, styles, sink, stats, context.background_layers);
    }
    detail::paint_node(root, styles, sink, stats, effective_context, Frame{}, PaintScope{},
                       detail::ClipScope{}, pass);
    perf::bump(perf::Counter::PaintPass);
    perf::bump(perf::Counter::PaintNodes, stats.nodes);
    perf::bump(perf::Counter::PaintCulledNodes, stats.culled_nodes);
    return stats;
}

} // namespace tessera::ui::paint
