// SPDX-License-Identifier: MIT

#pragma once

#include "paint_frame.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <optional>

namespace tessera::ui::paint::detail {

// A border on a rounded box drawn as one ring (uniform width, colour and radius).
struct RingBorder {
    rhi::Color color;
    float width = 0.0f;
    float radius = 0.0f;
};

// `frame` maps the shape clip an elliptical corner needs into device space.
void paint_background(const style::ComputedStyle& style, const rhi::Rect& rect, const Frame& frame,
                      float opacity, const rhi::Color& current, PaintSink& sink, PaintStats& stats);

// Four edge strips; a rounded uniform border uses `rounded_ring` instead.
void paint_borders(const style::ComputedStyle& style, const rhi::Rect& rect, float opacity,
                   const rhi::Color& current, float device_scale, PaintSink& sink,
                   PaintStats& stats);

// The `dashed`/`dotted` border path (issue #1885): each painted side is split into dash/dot
// segments along its edge instead of one strip. A uniform dashed border on a rounded box also
// carries its pattern around the corner arcs, the way Chromium strokes the rounded perimeter; the
// border-box corner clip (mapped through `frame`, like a gradient) trims the outer edge. Mixed
// sides keep rectangular strips, and a rotation or skew that a rounded clip cannot represent falls
// back to square corners. A solid side on the same node still paints as one piece.
//
// `cull` is `PaintContext::cull` (world space) or null. On a border with many dashes the ones that
// cannot reach it are not emitted, so a tall box in a scroller costs what is visible; the pattern
// keeps its phase. Returns true when dashes were dropped: such an emission is only valid for this
// cull rect, so the caller must not keep it in the per-node paint cache.
[[nodiscard]] bool paint_dashed_borders(const style::ComputedStyle& style, const rhi::Rect& rect,
                                        const Frame& frame, float opacity,
                                        const rhi::Color& current, float device_scale,
                                        const rhi::Rect* cull, PaintSink& sink, PaintStats& stats);

[[nodiscard]] std::optional<RingBorder> rounded_ring(const style::ComputedStyle& style,
                                                     const rhi::Rect& rect, float opacity,
                                                     const rhi::Color& current, float device_scale);

} // namespace tessera::ui::paint::detail
