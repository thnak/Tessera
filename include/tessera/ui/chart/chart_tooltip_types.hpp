// SPDX-License-Identifier: MIT
//
// The records of the tooltip model (chart_tooltip.hpp): split out so the overlay model
// (chart_overlay_model.hpp, held by OptionsChartRaster) can carry a tooltip without including the
// raster header. Plain data; coordinates are raster pixels.

#pragma once

#include "tessera/rendering/path/path_model.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct ChartTooltipEntry {
    std::size_t series = 0; // index in the probed spec
    std::size_t index = 0;  // category index (bar, line, area) or source point index (scatter)
    std::string series_name;
    std::string
        value_text; // "12.5", or "(3, 4.5)" for a scatter point, "(3, 4.5, 10)" for a bubble
    rendering::path::Rgba8 color;
    double value = 0.0; // the y value
};

struct ChartCrosshair {
    bool vertical = false; // a line at `x` from the plot top to its bottom
    bool horizontal = false;
    float x = 0.0f;
    float y = 0.0f;
};

struct ChartTooltip {
    bool visible = false;
    std::string title; // category name, or the x value of a scatter point
    std::vector<ChartTooltipEntry> entries;
    ChartCrosshair crosshair;
    // Where the tooltip attaches, raster pixels: the data anchor, the pointer (follow_cursor), or
    // the fixed position (tooltip.fixed, offset by the plot origin).
    rendering::path::PointF position;
};

} // namespace tessera::ui::chart
