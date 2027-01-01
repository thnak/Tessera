// SPDX-License-Identifier: MIT
//
// The direct-paint half of `AppHost` (issue #1112, ADR-135): `paint_scene` builds the one
// PaintContext the host paints with — the pipeline's animated view, canvas colour, background
// layers, effective node paint hook, and media snapshot. Split out of `host.cpp`, which is at
// its size budget, in the same way as `host_appearance.cpp` and `host_viewport.cpp`.

#include "host_impl.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

namespace tessera::app {

ui::paint::PaintStats AppHost::paint_scene(ui::paint::PaintSink& sink,
                                           ui::paint::PaintContext context) {
    const diagnostics::TraceSpan paint_trace(impl_->config.trace, "paint",
                                             diagnostics::TraceCategory::Paint);
    // The paint stage bracket (Phase 1): the window and web drivers paint through here, so this is
    // the paint half the recorded sample carries. The pipeline's own paint_frame brackets its
    // overloads the same way for direct pipeline users.
    impl_->ensure_cascade();
    const ui::frame::FrameStageTimer paint_timer(impl_->loop.stage_clock());
    const ui::frame::InterpolationPaintView animated = impl_->pipeline->interpolation_view();
    if (!animated.empty()) {
        context.view = &animated;
    }
    if (!context.canvas.has_value()) {
        context.canvas = impl_->canvas_color;
    }
    context.canvas_image = context.canvas_image || impl_->canvas_image_key != 0;
    if (context.background_layers == nullptr) {
        context.background_layers = impl_->pipeline->background_layer_cache();
    }
    // Content hooks of hosted nodes (#1112, ADR-135): the pipeline's effective hook (registered
    // hooks in add order, then the direct one) is what paint_frame forwards, so a figure host shows
    // up on this path too. A caller-supplied hook wins, mirroring how `view` and `canvas` fill only
    // when unset.
    if (context.node_hook == nullptr) {
        context.node_hook = impl_->pipeline->effective_node_paint_hook();
    }
    // Responsive images (#1299): the host's one media snapshot, the same one the cascade resolved
    // against, so a `@media` breakpoint and a `<source media>` re-select together. The host owns
    // the snapshot, so it is authoritative here; a test that wants another context calls
    // `paint::paint_scene` directly.
    context.image_media = impl_->pipeline->image_media_cache();
    context.media = impl_->media_context;
    impl_->pipeline->set_media_context(impl_->media_context);
    const ui::paint::PaintStats stats =
        ui::paint::paint_scene(impl_->root, *impl_->provider, sink, context);
    impl_->last_paint_ms = paint_timer.elapsed_ms();
    return stats;
}

ui::paint::PaintStats AppHost::paint_subtree(const ui::Node& node, ui::paint::PaintSink& sink,
                                             ui::paint::PaintContext context) {
    impl_->ensure_cascade();
    const ui::frame::FrameStageTimer paint_timer(impl_->loop.stage_clock());
    const ui::frame::InterpolationPaintView animated = impl_->pipeline->interpolation_view();
    if (!animated.empty()) {
        context.view = &animated;
    }
    // No canvas colour here: it is laid over the root box of the pass, and a subtree (a shared
    // element's snapshot) is not the window. Filling it would put an opaque rectangle of the page
    // colour behind every captured element.
    if (context.background_layers == nullptr) {
        context.background_layers = impl_->pipeline->background_layer_cache();
    }
    if (context.node_hook == nullptr) {
        context.node_hook = impl_->pipeline->effective_node_paint_hook();
    }
    context.image_media = impl_->pipeline->image_media_cache();
    context.media = impl_->media_context;
    impl_->pipeline->set_media_context(impl_->media_context);
    const ui::paint::PaintStats stats =
        ui::paint::paint_scene(node, *impl_->provider, sink, context);
    impl_->last_paint_ms = paint_timer.elapsed_ms();
    return stats;
}

ui::frame::FramePaint AppHost::paint(ui::paint::PaintSink& sink, bool force) {
    Impl& state = *impl_;
    state.ensure_cascade();
    const rendering::RedrawPlan& plan = state.last_render.redraw_plan;
    ui::frame::FramePaint painted;
    if (force && !plan.full_redraw && plan.scissors.empty()) {
        // A forced paint with no plan (first exposure, post-recovery) must still cover the window;
        // the plan-driven overload would return without painting because it has no regions.
        painted = state.pipeline->paint_frame(state.root, *state.provider, sink, true);
    } else {
        painted = state.pipeline->paint_frame(state.root, *state.provider, sink, plan, force);
    }
    state.last_paint_ms = painted.paint_ms; // the recorded sample's paint half (P1)
    return painted;
}

} // namespace tessera::app
