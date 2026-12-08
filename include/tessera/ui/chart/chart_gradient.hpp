// SPDX-License-Identifier: MIT
//
// Gradient fill of the options-object chart API (docs/design/chart-apexcharts-parity.md section 2).
// The path seam has no gradient paint (path_model.hpp: solid fills and basic strokes only), and the
// stylesheet gradients paint boxes, not paths. The closest honest form is stepped bands: the shape
// outline (a bar, a rounded bar, an area) is cut by parallel slabs into polygons, each filled with
// the gradient colour at its middle. Interior band edges are snapped to whole pixels so
// neighbouring bands share an exact edge and leave no antialiasing seam; the outer edges are the
// shape's own. The number of bands follows the shape's extent (about one band per
// kMinGradientBandPx pixels, at most kMaxGradientBands), so a tall bar steps in small, nearly
// invisible increments.

#pragma once

#include "tessera/rendering/path/path_model.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;

inline constexpr int kMaxGradientBands = 48;
inline constexpr float kMinGradientBandPx = 2.0f;

enum class ChartGradientDirection : std::uint8_t {
    Vertical,  // from the top edge to the bottom edge
    Horizontal // from the left edge to the right edge
};

struct ChartGradientSpec {
    ChartGradientDirection direction = ChartGradientDirection::Vertical;
    path::Rgba8 from; // colour (and opacity) at the top or left edge
    path::Rgba8 to;   // colour (and opacity) at the bottom or right edge
};

struct ChartGradientBand {
    std::vector<path::PointF> polygon;
    path::Rgba8 color;
};

// Straight-alpha interpolation of all four channels, t clamped to 0..1, rounded to nearest.
[[nodiscard]] path::Rgba8 mix_rgba(path::Rgba8 a, path::Rgba8 b, float t) noexcept;

// Sutherland-Hodgman clip of `polygon` to lo <= coordinate <= hi, the coordinate being y
// (vertical) or x (horizontal). A concave polygon may come back with zero-width bridges, which fill
// nothing. Empty when the polygon lies outside the slab.
[[nodiscard]] std::vector<path::PointF> clip_polygon_to_slab(std::span<const path::PointF> polygon,
                                                             ChartGradientDirection axis, float lo,
                                                             float hi);

// The bands that tile `polygon` along the gradient axis, in order from the from-edge. Empty for a
// polygon with fewer than three points or no extent along the axis.
[[nodiscard]] std::vector<ChartGradientBand> gradient_bands(std::span<const path::PointF> polygon,
                                                            const ChartGradientSpec& spec);

} // namespace tessera::ui::chart
