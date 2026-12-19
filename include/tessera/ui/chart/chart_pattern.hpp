// SPDX-License-Identifier: MIT
//
// Pattern fills of the options-object chart API (docs/design/chart-apexcharts-parity.md section 2):
// hatch geometry for vertical, horizontal and slanted lines, squares and circles, clipped
// analytically to a rectangle (a bar) or to a pie or donut sector. The stylesheet engine has no
// repeating-gradient and the path seam has no pattern paint, so the chart layer generates the
// geometry itself and draws it as PathShapes.
//
//  - Lines are clipped exactly: each hatch line is intersected with the region as an interval on
//  the
//    line (slab intervals for a rectangle; disc, hole and wedge intervals for a sector), so the
//    endpoints sit on the region's boundary and nothing needs a stencil or a mask.
//  - Squares are clipped exactly against a rectangle (axis-aligned intersection) and circles are
//    cut by a convex polygon clip; in a sector an element is kept only when it lies wholly inside
//    (the whole-element rule), so no mark crosses a sector edge or the hole.
//  - The pattern is anchored at `origin`, not at the shape, so equal origins make neighbouring bars
//    line up and an animated bar reveals a fixed pattern instead of dragging it along.
// Deterministic: no clock or random state. Bounded: at most kMaxHatchElements lines, squares or
// circles per call, so an absurd spacing on a huge shape cannot allocate without limit.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

inline constexpr std::size_t kMaxHatchElements = 4096;
inline constexpr float kMinPatternSpacing = 2.0f;
inline constexpr float kMaxPatternSpacing = 64.0f;

enum class ChartPatternKind : std::uint8_t {
    VerticalLines,
    HorizontalLines,
    SlantedLines, // 45 degrees, running from the lower left to the upper right on screen
    Squares,
    Circles
};

[[nodiscard]] std::string_view chart_pattern_name(ChartPatternKind kind) noexcept;
[[nodiscard]] std::optional<ChartPatternKind>
chart_pattern_from_name(std::string_view name) noexcept;

struct ChartPatternStyle {
    ChartPatternKind kind = ChartPatternKind::SlantedLines;
    // Distance between hatch lines (measured across them) or between square and circle centres.
    float spacing = 6.0f;
    float line_width = 1.5f; // stroke width of the lines kinds
    // Side of a square or diameter of a circle; 0 means half the spacing.
    float element_size = 0.0f;
};

struct ChartHatchLine {
    path::PointF a;
    path::PointF b;
};

struct ChartHatch {
    std::vector<ChartHatchLine> lines; // stroked with line_width
    // Closed polygons to fill (squares and circles, already clipped).
    std::vector<std::vector<path::PointF>> polygons;
    float line_width = 0.0f;
};

// A circular sector or ring segment, angles in radians in screen space (y down, an increasing angle
// turns clockwise on screen), the same convention as chart_pie.hpp. The sweep is |end - start|; a
// sweep of 2 pi or more is the full disc or ring.
struct ChartSector {
    path::PointF center;
    float inner_radius = 0.0f;
    float outer_radius = 1.0f;
    float start_angle = 0.0f;
    float end_angle = 0.0f;
};

// True when `p` lies in the sector (boundary included, within a small tolerance).
[[nodiscard]] bool point_in_sector(const ChartSector& sector, path::PointF p) noexcept;

// Hatch inside `rect`. An empty hatch for an empty rect, a non-finite or out of range spacing
// (kMinPatternSpacing..kMaxPatternSpacing is clamped, not refused) or a non-finite origin.
[[nodiscard]] ChartHatch hatch_rect(const rendering::rhi::Rect& rect,
                                    const ChartPatternStyle& style, path::PointF origin);

// Hatch inside a convex polygon given in the order of rounded_rect_polygon (clockwise on screen:
// the interior is to the left of each edge in coordinate order, cross(b - a, q - a) >= 0). Lines
// are clipped exactly (Cyrus-Beck) and squares and circles by a convex polygon clip, so a rounded
// bar keeps its hatch inside the rounded outline. Empty for fewer than three points.
[[nodiscard]] ChartHatch hatch_convex(std::span<const path::PointF> polygon,
                                      const ChartPatternStyle& style, path::PointF origin);

// Hatch inside `sector`.
[[nodiscard]] ChartHatch hatch_sector(const ChartSector& sector, const ChartPatternStyle& style,
                                      path::PointF origin);

// The hatch as draw shapes: one stroke shape for all lines (butt caps) and one fill shape for all
// polygons, both `color`; an empty part adds no shape.
[[nodiscard]] std::vector<path::PathShape> hatch_shapes(const ChartHatch& hatch, path::Rgba8 color);

} // namespace tessera::ui::chart
