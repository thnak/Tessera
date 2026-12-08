// SPDX-License-Identifier: MIT
//
// Windowing a ChartSpec by a viewport (docs/design/chart-interaction.md section 1): the full data
// domain of a spec, and the spec to draw for a zoom window. Pure functions.
//
// A category chart (bar, line, area) has the x domain [0, N) in category indices; a window keeps
// the categories from floor(lo) to ceil(hi) (whole categories: the window quantizes). A scatter or
// bubble chart has the x and y extents of its points; a window becomes xaxis.min/max and
// yaxis.min/max (the layout drops marks outside). The y window of a category chart becomes
// yaxis.min/max; a y window equal to the full y domain leaves the axis to the nice scale.

#pragma once

#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_viewport.hpp"

#include <cstddef>

namespace tessera::ui::chart {

struct ChartDomain {
    ChartWindow x;
    ChartWindow y;
};

// The extent of the data (or the forced axis bounds): never empty (a flat or missing extent is
// widened), always finite.
[[nodiscard]] ChartDomain chart_domain(const ChartSpec& spec);

struct ChartWindowedSpec {
    ChartSpec spec;
    // Categories dropped before the first drawn one: drawn category i is source category
    // category_offset + i.
    std::size_t category_offset = 0;
};

// `auto_scale`: ignore `y` and fit the y axis to the data inside `x` (5 percent padding; bars and
// areas include 0).
[[nodiscard]] ChartWindowedSpec apply_chart_window(const ChartSpec& spec, const ChartDomain& full,
                                                   const ChartWindow& x, const ChartWindow& y,
                                                   bool auto_scale);

} // namespace tessera::ui::chart
