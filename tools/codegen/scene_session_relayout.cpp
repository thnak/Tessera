// SPDX-License-Identifier: MIT
//
// The preview session's relayout entry points (issue #408 posture, viewport/theme changes):
// split out of `scene_session.cpp` at the size limit. A relayout re-runs layout (and, when the
// theme or viewport moved, the style resolution) over the built scene; posture changes never
// rebuild the scene itself.

#include "scene_layout.hpp"
#include "scene_session.hpp"
#include "scene_stylesheet.hpp"

#include <cstdint>
#include <optional>
#include <utility>

namespace tessera::compiler::codegen::cli {

namespace ui = tessera::ui;
namespace hal = tessera::hal;

bool PreviewSession::relayout() {
    ui::layout::LayoutEngine engine(options_.measurer);
    const SceneLayoutResult laid_out =
        layout_scene(*root_, sheet_, engine, layout_metrics_, options_.measurer, &settle_);
    if (!laid_out.error.empty()) {
        return false;
    }
    metrics_ = laid_out.metrics;
    // The settle loop runs in the same call, so the first frame after a resize is already settled:
    // a container query that crossed a condition has re-styled and re-laid out before this returns
    // (issue #693's "no frame with the stale layout" criterion). A relayout round calls back into
    // `rebuild()`, which must not re-enter the loop, so the nested call is skipped.
    if (!in_settle_) {
        in_settle_ = true;
        (void)settle_.run();
        in_settle_ = false;
    }
    // A frame is owed even in the case where every box happens to land where it already was: the
    // viewport the picture is painted into changed, and `needs_frame()` is the caller's only
    // signal.
    root_->mark_dirty(ui::Dirty::Layout | ui::Dirty::Paint | ui::Dirty::Render);
    return true;
}

void PreviewSession::push_size_class() {
    // The class comes from the media context, not from `layout_metrics_.width` directly: the
    // context is what the stylesheet's `@media` rules resolve against, so the hook and a breakpoint
    // rule cannot disagree about which side of 600 px the viewport is on (issue #692).
    const ui::responsive::SizeClass next = ui::responsive::size_class_for(media_);
    if (next == pushed_size_class_) {
        return; // a resize inside one class costs nothing: no walk, no setter, no re-render
    }
    pushed_size_class_ = next;
    (void)environment_.push("breakpoint", ui::responsive::size_class_name(next));
}

bool PreviewSession::set_posture(hal::FoldPosture posture) {
    return relayout_at(layout_metrics_.width, layout_metrics_.height, layout_metrics_.dpi_scale,
                       posture, layout_metrics_.insets, layout_metrics_.cutouts);
}

bool PreviewSession::set_theme(std::optional<ui::style::PreparedStyleSheet> theme) {
    if (!built_ || !options_.prepared.has_value()) {
        return false;
    }
    if (theme.has_value()) {
        options_.prepared->set_theme(std::move(*theme));
    } else {
        options_.prepared->clear_theme();
    }
    sheet_ = options_.prepared->resolve(media_, &style_environment_);
    if (!relayout()) {
        return false;
    }
    ++cascade_generation_;
    return true;
}

bool PreviewSession::set_viewport(float width, float height, float dpi_scale) {
    return relayout_at(width, height, dpi_scale, layout_metrics_.posture, layout_metrics_.insets,
                       layout_metrics_.cutouts);
}

bool PreviewSession::relayout_at(float width, float height, float dpi_scale,
                                 hal::FoldPosture posture) {
    return relayout_at(width, height, dpi_scale, posture, layout_metrics_.insets,
                       layout_metrics_.cutouts);
}

bool PreviewSession::relayout_at(float width, float height, float dpi_scale,
                                 hal::FoldPosture posture, const hal::WindowInsets& insets,
                                 const hal::CutoutInfo& cutouts) {
    if (!built_) {
        return false;
    }
    SceneMetrics next = layout_metrics_;
    next.width = width;
    next.height = height;
    next.dpi_scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    next.posture = posture;
    next.insets = insets;
    next.cutouts = cutouts;
    if (next == layout_metrics_) {
        return false; // every layout input is already in force: no pass, and no frame owed
    }

    // The media context is the viewport, so the move can change what `@media` answers (issue #436).
    // It is re-resolved only when it actually can: the boolean comparison below is the same
    // `evaluate(list, context)` the cascade's resolve step makes, so a size that crosses no
    // breakpoint leaves `sheet_` - and the whole paint cache behind it - untouched.
    const ui::style::MediaContext media =
        preview_media_context(next.width, next.height, next.dpi_scale, next.posture);
    // The environment (ADR-074) moves with the safe area and the posture the same way: a sheet is
    // re-resolved only when a variable it reads has a new value.
    const ui::style::StyleEnvironment environment = preview_environment(next);
    const bool restyle =
        options_.prepared.has_value() &&
        (options_.prepared->media_answer_can_change(media_, media) ||
         options_.prepared->environment_answer_can_change(style_environment_, environment));
    const SceneMetrics previous = layout_metrics_;
    const ui::style::MediaContext previous_media = media_;
    const ui::style::StyleEnvironment previous_environment = style_environment_;

    layout_metrics_ = next;
    if (restyle) {
        sheet_ = options_.prepared->resolve(media, &environment);
    }
    media_ = media;
    style_environment_ = environment;
    // `useBreakpoint()` reads the same media context the `@media` rules do (issue #692), so the
    // class is pushed here, before the pass that will paint it. A resize inside one class pushes
    // nothing, exactly as in `AppHost`.
    push_size_class();
    if (!relayout()) {
        // The tree is left describing the boxes it actually has, so a caller cannot report a
        // viewport that was never applied. The re-resolve is undone with it.
        layout_metrics_ = previous;
        media_ = previous_media;
        style_environment_ = previous_environment;
        if (restyle) {
            sheet_ = options_.prepared->resolve(previous_media, &previous_environment);
        }
        return false;
    }
    if (restyle) {
        ++cascade_generation_;
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli
