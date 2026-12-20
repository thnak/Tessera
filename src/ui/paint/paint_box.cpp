// SPDX-License-Identifier: MIT

#include "paint_box.hpp"
#include "paint_frame.hpp"
#include "paint_properties.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace tessera::ui::paint::detail {

static void emit_rect(PaintSink& sink, const rhi::Rect& rect,
                      const std::optional<rhi::Color>& color, float opacity, std::size_t& counter) {
    if (!color || rect.width <= 0.0f || rect.height <= 0.0f) {
        return;
    }
    rhi::Color value = *color;
    value.a *= opacity;
    if (value.a <= 0.0f) {
        return;
    }
    sink.fill_rect(rect, value);
    ++counter;
}

void paint_background(const style::ComputedStyle& style, const rhi::Rect& rect, float opacity,
                      const rhi::Color& current, PaintSink& sink, PaintStats& stats) {
    const std::optional<rhi::Color> color = detail::background_color(style, current);
    if (!color || color->a <= 0.0f || opacity <= 0.0f) {
        return;
    }
    rhi::Color value = *color;
    value.a *= opacity;
    if (value.a <= 0.0f) {
        return;
    }

    const std::optional<float> radius = detail::uniform_radius(style);
    if (radius && *radius > 0.0f) {
        sink.fill_rounded_rect(rect, value, clamp_radius(*radius, rect));
    } else {
        sink.fill_rect(rect, value);
    }
    ++stats.backgrounds;
}

void paint_borders(const style::ComputedStyle& style, const rhi::Rect& rect, float opacity,
                   const rhi::Color& current, float device_scale, PaintSink& sink,
                   PaintStats& stats) {
    const detail::BorderWidths widths =
        detail::snap_border_widths(detail::border_widths(style, rect), device_scale);
    const float top = widths.top;
    const float right = widths.right;
    const float bottom = widths.bottom;
    const float left = widths.left;

    if (!(top > 0.0f) && !(right > 0.0f) && !(bottom > 0.0f) && !(left > 0.0f)) {
        return; // no border: skip the eight colour reads, every strip below would be empty
    }
    const float middle_height = rect.height - top - bottom;
    const std::array<std::optional<rhi::Color>, 4> colors = detail::border_colors(style, current);

    emit_rect(sink, rhi::Rect{rect.x, rect.y, rect.width, top}, colors[0], opacity, stats.borders);
    emit_rect(sink, rhi::Rect{rect.x + rect.width - right, rect.y + top, right, middle_height},
              colors[1], opacity, stats.borders);
    emit_rect(sink, rhi::Rect{rect.x, rect.y + rect.height - bottom, rect.width, bottom}, colors[2],
              opacity, stats.borders);
    emit_rect(sink, rhi::Rect{rect.x, rect.y + top, left, middle_height}, colors[3], opacity,
              stats.borders);
}

namespace {

// Bounded segment count per side: a huge box with a hairline border would otherwise emit tens of
// thousands of rects. Past the cap the side paints solid, so the loss is a dash pattern, not paint.
constexpr float kMaxBorderDashes = 4096.0f;

struct BorderDashPattern {
    float dash = 0.0f;
    float gap = 0.0f;
};

// Chromium is the pixel baseline (ADR-063), so its measured pattern is the one painted: a 1-2 CSS
// px dashed border is 3 on / 2 off, a wider one 2 on / 1 off, and a dotted border is one
// width-sized dot then one width of gap. Measured at 1x with a Chromium screenshot (issue #1885).
BorderDashPattern dash_pattern(BorderLineStyle line_style, float thickness) {
    if (line_style == BorderLineStyle::Dotted) {
        return BorderDashPattern{thickness, thickness};
    }
    return thickness <= 2.0f ? BorderDashPattern{3.0f * thickness, 2.0f * thickness}
                             : BorderDashPattern{2.0f * thickness, thickness};
}

// One border side: a solid side is one strip; a dashed/dotted side is cut into segments along its
// length. `horizontal` says which edge dimension the dash pattern runs along.
void emit_edge(PaintSink& sink, const rhi::Rect& strip, bool horizontal, BorderLineStyle line_style,
               float thickness, const std::optional<rhi::Color>& color, float opacity,
               PaintStats& stats) {
    if (!color || strip.width <= 0.0f || strip.height <= 0.0f || opacity <= 0.0f) {
        return;
    }
    rhi::Color value = *color;
    value.a *= opacity;
    if (value.a <= 0.0f) {
        return;
    }
    if (line_style == BorderLineStyle::Solid) {
        sink.fill_rect(strip, value);
        ++stats.borders;
        return;
    }
    const float length = horizontal ? strip.width : strip.height;
    const BorderDashPattern pattern = dash_pattern(line_style, thickness);
    const float period = pattern.dash + pattern.gap;
    if (!(period > 0.0f) || !(length > 0.0f) || std::ceil(length / period) > kMaxBorderDashes) {
        sink.fill_rect(strip, value);
        ++stats.borders;
        return;
    }
    for (float offset = 0.0f; offset < length; offset += period) {
        const float segment = std::min(pattern.dash, length - offset);
        if (segment <= 0.0f) {
            continue;
        }
        const rhi::Rect piece = horizontal
                                    ? rhi::Rect{strip.x + offset, strip.y, segment, strip.height}
                                    : rhi::Rect{strip.x, strip.y + offset, strip.width, segment};
        sink.fill_rect(piece, value);
        ++stats.borders;
    }
}

} // namespace

void paint_dashed_borders(const style::ComputedStyle& style, const rhi::Rect& rect,
                          const Frame& frame, float opacity, const rhi::Color& current,
                          float device_scale, PaintSink& sink, PaintStats& stats) {
    const detail::BorderWidths widths =
        detail::snap_border_widths(detail::border_widths(style, rect), device_scale);
    const float top = widths.top;
    const float right = widths.right;
    const float bottom = widths.bottom;
    const float left = widths.left;
    if (!(top > 0.0f) && !(right > 0.0f) && !(bottom > 0.0f) && !(left > 0.0f)) {
        return;
    }

    const std::array<BorderLineStyle, 4> line_styles = detail::border_line_styles(style);
    const std::array<std::optional<rhi::Color>, 4> colors = detail::border_colors(style, current);

    // A rounded border keeps its radius by clipping the strips to the rounded border box, the way
    // the solid path draws a ring. The clip is device-space state, so a transformed node maps it
    // through the frame (the gradient clip's rule); a rotation or skew that a rounded rect cannot
    // represent falls back to square corners instead of dropping the border.
    bool pushed_clip = false;
    const std::optional<float> radius = detail::uniform_radius(style);
    if (radius && *radius > 0.0f) {
        RoundedClip clip = detail::corner_clip(style, rect);
        if (frame.active) {
            if (const std::optional<RoundedClip> mapped = device_clip(clip, frame);
                mapped.has_value()) {
                clip = *mapped;
            } else {
                clip.top_left = 0.0f;
                clip.top_right = 0.0f;
                clip.bottom_right = 0.0f;
                clip.bottom_left = 0.0f;
            }
        }
        sink.push_clip(clip);
        ++stats.clips;
        pushed_clip = true;
    }

    const float middle_height = rect.height - top - bottom;
    emit_edge(sink, rhi::Rect{rect.x, rect.y, rect.width, top}, true, line_styles[0], top,
              colors[0], opacity, stats);
    emit_edge(sink, rhi::Rect{rect.x + rect.width - right, rect.y + top, right, middle_height},
              false, line_styles[1], right, colors[1], opacity, stats);
    emit_edge(sink, rhi::Rect{rect.x, rect.y + rect.height - bottom, rect.width, bottom}, true,
              line_styles[2], bottom, colors[2], opacity, stats);
    emit_edge(sink, rhi::Rect{rect.x, rect.y + top, left, middle_height}, false, line_styles[3],
              left, colors[3], opacity, stats);

    if (pushed_clip) {
        sink.pop_clip();
    }
}

// A border on a rounded box. The edge strips are rectangles and cannot follow a corner, so a
// uniform border (one width, one colour, one radius) is drawn as a ring: the rounded box minus the
// same box inset by the width, anti-aliased on both edges by the sink. A border with different
// widths or colours per side keeps the edge strips.
static bool same_rgba(const rhi::Color& lhs, const rhi::Color& rhs) {
    return lhs.r == rhs.r && lhs.g == rhs.g && lhs.b == rhs.b && lhs.a == rhs.a;
}

std::optional<RingBorder> rounded_ring(const style::ComputedStyle& style, const rhi::Rect& rect,
                                       float opacity, const rhi::Color& current,
                                       float device_scale) {
    const std::optional<float> radius = detail::uniform_radius(style);
    if (!radius || *radius <= 0.0f) {
        return std::nullopt;
    }
    const detail::BorderWidths widths =
        detail::snap_border_widths(detail::border_widths(style, rect), device_scale);
    if (widths.top <= 0.0f || widths.top != widths.right || widths.top != widths.bottom ||
        widths.top != widths.left) {
        return std::nullopt;
    }
    const std::array<std::optional<rhi::Color>, 4> colors = detail::border_colors(style, current);
    if (!colors[0] || !colors[1] || !colors[2] || !colors[3] ||
        !same_rgba(*colors[0], *colors[1]) || !same_rgba(*colors[0], *colors[2]) ||
        !same_rgba(*colors[0], *colors[3])) {
        return std::nullopt;
    }
    rhi::Color color = *colors[0];
    color.a *= opacity;
    if (color.a <= 0.0f) {
        return std::nullopt;
    }
    return RingBorder{color, widths.top, clamp_radius(*radius, rect)};
}

} // namespace tessera::ui::paint::detail
