// SPDX-License-Identifier: MIT
//
// The two `FramePipeline::paint_frame` overloads (split out of `frame_pipeline.cpp`, which is at
// its source-size budget): build the paint context (caches lent, cull rect from the redraw plan)
// and run one paint pass.

#include "redraw_cull.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

namespace tessera::ui::frame {

FramePaint FramePipeline::paint_frame(const Node& root, paint::StyleProvider& styles,
                                      paint::PaintSink& sink, bool force) const {
    FramePaint result;
    // The paint stage bracket (Phase 1 production timers): context build plus one paint pass.
    const FrameStageTimer paint_timer(stage_clock_);
    if (!frame_due_ && !force) {
        return result;
    }
    const diagnostics::TraceSpan paint_trace(trace_, "paint", diagnostics::TraceCategory::Paint);
    const InterpolationPaintView view = interpolation_view();
    if (!view.empty()) {
        ++retain_epoch_; // a view paints without the cache, so it cannot drop a retained layer
    }
    paint::PaintContext context;
    context.reduce_effects = reduce_effects_;
    context.high_contrast = high_contrast_;
    context.glass = config_.glass;
    context.node_hook = effective_node_paint_hook();
    // The parse cache is cheap and always on: an entry is per style identity, so it is bounded by
    // the number of distinct `background-image` values in the tree, and turning it off would put
    // the per-frame re-parse back on the hot path.
    context.background_layers = &background_layers_;
    context.text_layout_cache = &text_layout_cache_;
    // Responsive images: the same media snapshot and parse cache every paint of this pipeline uses,
    // so a `<source media>` re-selects with the cascade (#1299).
    context.image_media = &image_media_;
    context.media = media_context_;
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
    result.paint_ms = paint_timer.elapsed_ms();
    result.painted = true;
    return result;
}

FramePaint FramePipeline::paint_frame(const Node& root, paint::StyleProvider& styles,
                                      paint::PaintSink& sink, const rendering::RedrawPlan& plan,
                                      bool force) const {
    FramePaint result;
    const FrameStageTimer paint_timer(stage_clock_);
    if (!frame_due_ && !force) {
        return result;
    }
    const diagnostics::TraceSpan paint_trace(trace_, "paint", diagnostics::TraceCategory::Paint);
    const InterpolationPaintView view = interpolation_view();
    if (!view.empty()) {
        ++retain_epoch_; // a view paints without the cache, so it cannot drop a retained layer
    }
    paint::PaintContext context;
    context.reduce_effects = reduce_effects_;
    context.high_contrast = high_contrast_;
    context.glass = config_.glass;
    context.node_hook = effective_node_paint_hook();
    context.background_layers = &background_layers_;
    context.text_layout_cache = &text_layout_cache_;
    // Responsive images: the same media snapshot and parse cache every paint of this pipeline uses,
    // so a `<source media>` re-selects with the cascade (#1299).
    context.image_media = &image_media_;
    context.media = media_context_;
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
        result.paint_ms = paint_timer.elapsed_ms();
        result.painted = true;
        return result;
    }
    if (plan.scissors.empty()) {
        return result;
    }
    ++retain_epoch_; // a partial repaint cannot reach a layer's sink, see retain_epoch_
    paint::ClippedPaintSink clipped(sink, plan.scissors);
    result.stats = paint::paint_scene(root, styles, clipped, context);
    result.paint_ms = paint_timer.elapsed_ms();
    result.painted = true;
    return result;
}

} // namespace tessera::ui::frame
