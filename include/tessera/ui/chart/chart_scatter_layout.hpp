// SPDX-License-Identifier: MIT
//
// Scatter and bubble layout for the options-object chart API (docs/design/chart-options-api.md).
// Pure geometry: data points in, plot-pixel circles out. A point with a finite size z is a bubble
// whose area is proportional to z; without one it is a plain scatter dot of the minimum radius.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cstddef>
#include <limits>
#include <span>
#include <vector>

namespace tessera::ui::chart {

struct ChartScatterPoint {
    double x = 0.0;
    double y = 0.0;
    double z = std::numeric_limits<double>::quiet_NaN(); // bubble size; NaN for a plain scatter
};

struct ChartScatterLayoutInput {
    rendering::rhi::Rect plot;
    double x_min = 0.0;
    double x_max = 1.0;
    double y_min = 0.0;
    double y_max = 1.0;
    float min_radius = 3.0f;
    float max_radius = 20.0f;
    // The size domain mapped onto [min_radius, max_radius]. When size_max <= size_min it is taken
    // from the finite z values of the points.
    double size_min = 0.0;
    double size_max = 0.0;
    std::span<const ChartScatterPoint> points;
};

struct ChartScatterMark {
    rendering::path::PointF center;
    float radius = 0.0f;
    std::size_t index = 0; // into the input points
};

// Non-finite points and points whose centre falls outside the plot are omitted; index keeps the
// source position, so a probe hit maps back to the data. Empty for an empty plot or a domain with
// max <= min.
[[nodiscard]] std::vector<ChartScatterMark> layout_scatter(const ChartScatterLayoutInput& input);

} // namespace tessera::ui::chart
