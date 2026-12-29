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

void paint_background(const style::ComputedStyle& style, const rhi::Rect& rect, const Frame& frame,
                      float opacity, const rhi::Color& current, PaintSink& sink,
                      PaintStats& stats) {
    const std::optional<rhi::Color> color = detail::background_color(style, current);
    if (!color || color->a <= 0.0f || opacity <= 0.0f) {
        return;
    }
    rhi::Color value = *color;
    value.a *= opacity;
    if (value.a <= 0.0f) {
        return;
    }

    const std::optional<float> radius = detail::uniform_radius(style, rect);
    std::optional<ShapeClipDraw> ellipse;
    if (const auto elliptical = detail::elliptical_radius(style, rect)) {
        ellipse = detail::elliptical_clip_draw(*elliptical, rect, frame);
    }
    if (ellipse) {
        // The renderer's rounded fill is circular; an elliptical box is a fill under its shape.
        sink.push_shape_clip(*ellipse);
        sink.fill_rect(rect, value);
        sink.pop_clip();
    } else if (radius && *radius > 0.0f) {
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

// Emits dash pieces, dropping the ones that cannot reach the cull rect (null keeps every piece).
// The callers still step the whole pattern, so a kept piece has the exact position it has in an
// unculled paint: culling never moves the phase.
struct DashEmitter {
    PaintSink& sink;
    PaintStats& stats;
    const rhi::Rect* cull = nullptr; // in the border's paint space, slack included
    bool trimmed = false;

    void fill(const rhi::Rect& piece, const rhi::Color& value) {
        if (cull != nullptr && (piece.right() <= cull->x || piece.x >= cull->right() ||
                                piece.bottom() <= cull->y || piece.y >= cull->bottom())) {
            trimmed = true;
            return;
        }
        sink.fill_rect(piece, value);
        ++stats.borders;
    }
};

// One border side: a solid side is one strip; a dashed/dotted side is cut into segments along its
// length. `horizontal` says which edge dimension the dash pattern runs along.
void emit_edge(DashEmitter& out, const rhi::Rect& strip, bool horizontal,
               BorderLineStyle line_style, float thickness, const std::optional<rhi::Color>& color,
               float opacity) {
    if (!color || strip.width <= 0.0f || strip.height <= 0.0f || opacity <= 0.0f) {
        return;
    }
    rhi::Color value = *color;
    value.a *= opacity;
    if (value.a <= 0.0f) {
        return;
    }
    if (line_style == BorderLineStyle::Solid) {
        out.fill(strip, value);
        return;
    }
    const float length = horizontal ? strip.width : strip.height;
    const BorderDashPattern pattern = dash_pattern(line_style, thickness);
    const float period = pattern.dash + pattern.gap;
    if (!(period > 0.0f) || !(length > 0.0f) || std::ceil(length / period) > kMaxBorderDashes) {
        out.fill(strip, value);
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
        out.fill(piece, value);
    }
}

constexpr float kPi = 3.14159265358979323846f;

bool same_color(const std::optional<rhi::Color>& lhs,
                const std::optional<rhi::Color>& rhs) noexcept {
    if (lhs.has_value() != rhs.has_value()) {
        return false;
    }
    if (!lhs.has_value()) {
        return true;
    }
    return lhs->r == rhs->r && lhs->g == rhs->g && lhs->b == rhs->b && lhs->a == rhs->a;
}

// A dash interval along one corner arc. The band between the outer radius and the border's inner
// edge is one device pixel wide per sample, so a dash follows the arc as a short pixel run; the
// rounded outer clip trims anything the square samples poke past the radius. `theta_begin` and
// `theta_end` run from the straight edge into the corner (clockwise in screen space).
void emit_arc_dash(DashEmitter& out, float cx, float cy, float radius, float thickness,
                   float theta_begin, float theta_end, const rhi::Color& value) {
    const float span = std::fabs(theta_end - theta_begin) * radius;
    if (!(span > 0.0f)) {
        return;
    }
    const int steps = std::max(1, static_cast<int>(std::ceil(span / 0.5f)));
    for (int step = 0; step < steps; ++step) {
        const float t = (static_cast<float>(step) + 0.5f) / static_cast<float>(steps);
        const float theta = theta_begin + (theta_end - theta_begin) * t;
        const float center_x = cx + radius * std::cos(theta);
        const float center_y = cy + radius * std::sin(theta);
        out.fill(rhi::Rect{center_x - thickness * 0.5f, center_y - thickness * 0.5f, thickness,
                           thickness},
                 value);
    }
}

// One edge of a uniform dashed border on a rounded box: its straight run between the corner arcs,
// with the dash pattern continued around the two arcs that edge owns (the top edge owns the two top
// corners, the bottom edge the two bottom ones, so every arc is painted exactly once).
bool emit_rounded_edge(DashEmitter& out, const rhi::Rect& rect, float radius, float thickness,
                       BorderDashPattern pattern, const rhi::Color& value, bool bottom) {
    const float band_radius = radius - thickness * 0.5f;
    if (!(band_radius > 0.1f)) {
        return false;
    }
    const float arc_length = 0.5f * kPi * band_radius;
    const float straight = std::max(0.0f, rect.width - 2.0f * radius);
    const float length = 2.0f * arc_length + straight;
    const float period = pattern.dash + pattern.gap;
    if (!(period > 0.0f) || std::ceil(length / period) > kMaxBorderDashes) {
        return false;
    }
    const float center_y = bottom ? rect.y + rect.height - radius : rect.y + radius;
    const float straight_y = bottom ? rect.y + rect.height - thickness : rect.y;
    const float start_center_x = rect.x + radius;
    const float end_center_x = rect.x + rect.width - radius;
    // Screen space has y down: the top edge leaves the start corner upward (pi -> 3pi/2) and
    // reaches the end corner from above (3pi/2 -> 2pi); the bottom edge mirrors those.
    const float start_angle = kPi;
    const float corner_angle = bottom ? kPi * 0.5f : kPi * 1.5f;
    const float end_angle = bottom ? 0.0f : kPi * 2.0f;
    for (float offset = 0.0f; offset < length; offset += period) {
        const float begin = offset;
        const float end = std::min(offset + pattern.dash, length);
        if (!(end > begin)) {
            continue;
        }
        if (begin < arc_length) {
            const float part_end = std::min(end, arc_length);
            const float t_begin = begin / arc_length;
            const float t_end = part_end / arc_length;
            emit_arc_dash(out, start_center_x, center_y, band_radius, thickness,
                          start_angle + (corner_angle - start_angle) * t_begin,
                          start_angle + (corner_angle - start_angle) * t_end, value);
        }
        const float straight_begin = std::max(begin, arc_length);
        const float straight_end = std::min(end, arc_length + straight);
        if (straight_end > straight_begin && straight > 0.0f) {
            out.fill(rhi::Rect{start_center_x + (straight_begin - arc_length), straight_y,
                               straight_end - straight_begin, thickness},
                     value);
        }
        if (end > arc_length + straight) {
            const float part_begin = std::max(begin, arc_length + straight);
            const float t_begin = (part_begin - arc_length - straight) / arc_length;
            const float t_end = (end - arc_length - straight) / arc_length;
            emit_arc_dash(out, end_center_x, center_y, band_radius, thickness,
                          corner_angle + (end_angle - corner_angle) * t_begin,
                          corner_angle + (end_angle - corner_angle) * t_end, value);
        }
    }
    return true;
}

// Below this many dashes around the box the border is emitted whole: trimming it saves little, and
// a trimmed border cannot be kept in the per-node paint cache.
constexpr float kMinCulledDashes = 128.0f;

// `cull` (world space) in the space the border is painted in, grown by the pixel of antialiasing
// slack `reaches_cull` carries. Null when the border is too small to be worth trimming, or when the
// rect cannot be placed.
std::optional<rhi::Rect> dash_cull(const rhi::Rect* cull, const Frame& frame, const rhi::Rect& rect,
                                   const detail::BorderWidths& widths) {
    if (cull == nullptr) {
        return std::nullopt;
    }
    const float thickness = std::max({widths.top, widths.right, widths.bottom, widths.left});
    // The shortest period is two widths, so the perimeter holds about (width + height) / thickness
    // dashes at most.
    if (!((rect.width + rect.height) / thickness > kMinCulledDashes)) {
        return std::nullopt;
    }
    constexpr float kEdge = 1.0f;
    const rhi::Rect grown{cull->x - kEdge, cull->y - kEdge, cull->width + 2.0f * kEdge,
                          cull->height + 2.0f * kEdge};
    const rhi::Rect local = frame.active ? transformed_aabb(frame.inverse, grown) : grown;
    if (!std::isfinite(local.x) || !std::isfinite(local.y) || !std::isfinite(local.width) ||
        !std::isfinite(local.height)) {
        return std::nullopt;
    }
    return local;
}

} // namespace

bool paint_dashed_borders(const style::ComputedStyle& style, const rhi::Rect& rect,
                          const Frame& frame, float opacity, const rhi::Color& current,
                          float device_scale, const rhi::Rect* cull, PaintSink& sink,
                          PaintStats& stats) {
    const detail::BorderWidths widths =
        detail::snap_border_widths(detail::border_widths(style, rect), device_scale);
    const float top = widths.top;
    const float right = widths.right;
    const float bottom = widths.bottom;
    const float left = widths.left;
    if (!(top > 0.0f) && !(right > 0.0f) && !(bottom > 0.0f) && !(left > 0.0f)) {
        return false;
    }
    const std::optional<rhi::Rect> local_cull = dash_cull(cull, frame, rect, widths);
    DashEmitter out{sink, stats, local_cull.has_value() ? &*local_cull : nullptr};

    const std::array<BorderLineStyle, 4> line_styles = detail::border_line_styles(style);
    const std::array<std::optional<rhi::Color>, 4> colors = detail::border_colors(style, current);

    // A rounded border keeps its radius by clipping the strips to the rounded border box, the way
    // the solid path draws a ring. The clip is device-space state, so a transformed node maps it
    // through the frame (the gradient clip's rule); a rotation or skew that a rounded rect cannot
    // represent falls back to square corners instead of dropping the border.
    bool pushed_clip = false;
    const std::optional<float> radius = detail::uniform_radius(style, rect);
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
    // A uniform dashed/dotted border on a rounded box follows the corners (Chromium's dash strokes
    // the rounded perimeter). Detect the uniform case so the two horizontal edges own the arcs;
    // mixed sides keep the clipped strips, whose square corners the clip trims.
    const float clamped_radius =
        radius ? std::min(*radius, std::min(rect.width, rect.height) * 0.5f) : 0.0f;
    const bool uniform = clamped_radius > 0.0f && line_styles[0] != BorderLineStyle::Solid &&
                         line_styles[0] == line_styles[1] && line_styles[1] == line_styles[2] &&
                         line_styles[2] == line_styles[3] && top == right && right == bottom &&
                         bottom == left && same_color(colors[0], colors[1]) &&
                         same_color(colors[1], colors[2]) && same_color(colors[2], colors[3]);
    if (uniform && colors[0].has_value() && opacity > 0.0f) {
        rhi::Color value = *colors[0];
        value.a *= opacity;
        const BorderDashPattern pattern = dash_pattern(line_styles[0], top);
        const bool top_painted =
            emit_rounded_edge(out, rect, clamped_radius, top, pattern, value, false);
        const bool bottom_painted =
            emit_rounded_edge(out, rect, clamped_radius, top, pattern, value, true);
        if (!top_painted) {
            emit_edge(out, rhi::Rect{rect.x, rect.y, rect.width, top}, true, line_styles[0], top,
                      colors[0], opacity);
        }
        if (!bottom_painted) {
            emit_edge(out, rhi::Rect{rect.x, rect.y + rect.height - bottom, rect.width, bottom},
                      true, line_styles[2], bottom, colors[2], opacity);
        }
        const float side_height = std::max(0.0f, rect.height - 2.0f * clamped_radius);
        if (side_height > 0.0f) {
            emit_edge(out, rhi::Rect{rect.x, rect.y + clamped_radius, left, side_height}, false,
                      line_styles[3], left, colors[3], opacity);
            emit_edge(
                out,
                rhi::Rect{rect.x + rect.width - right, rect.y + clamped_radius, right, side_height},
                false, line_styles[1], right, colors[1], opacity);
        }
    } else {
        emit_edge(out, rhi::Rect{rect.x, rect.y, rect.width, top}, true, line_styles[0], top,
                  colors[0], opacity);
        emit_edge(out, rhi::Rect{rect.x + rect.width - right, rect.y + top, right, middle_height},
                  false, line_styles[1], right, colors[1], opacity);
        emit_edge(out, rhi::Rect{rect.x, rect.y + rect.height - bottom, rect.width, bottom}, true,
                  line_styles[2], bottom, colors[2], opacity);
        emit_edge(out, rhi::Rect{rect.x, rect.y + top, left, middle_height}, false, line_styles[3],
                  left, colors[3], opacity);
    }

    if (pushed_clip) {
        sink.pop_clip();
    }
    return out.trimmed;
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
    const std::optional<float> radius = detail::uniform_radius(style, rect);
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
