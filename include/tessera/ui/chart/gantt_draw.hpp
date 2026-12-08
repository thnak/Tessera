// SPDX-License-Identifier: MIT
//
// Gantt drawing as path shapes (no text): non-working shading, timeline grid lines, group summary
// bars, task bars with the done part solid and the remaining part a faint fill with a slanted
// hatch (chart_pattern.hpp), rounded corners (chart_shape.hpp), milestone diamonds, dependency
// arrows and the today line. Critical-path bars and arrows take their own colors. Draw order is
// fixed and deterministic.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/chart/chart_pattern.hpp"
#include "tessera/ui/chart/gantt_layout.hpp"

#include <vector>

namespace tessera::ui::chart {

struct GanttStyle {
    path::Rgba8 background{255, 255, 255, 255};
    path::Rgba8 shading{238, 241, 246, 255};
    path::Rgba8 grid{222, 226, 233, 255};
    path::Rgba8 bar{64, 120, 200, 255};
    path::Rgba8 critical{205, 84, 52, 255};
    path::Rgba8 group{58, 66, 84, 255};
    path::Rgba8 milestone{120, 82, 176, 255};
    path::Rgba8 arrow{104, 112, 130, 255};
    path::Rgba8 today{214, 48, 72, 255};
    std::uint8_t remaining_alpha = 70; // opacity of the not-yet-done fill
    float bar_radius = 4.0f;
    float arrow_width = 1.5f;
    float arrow_head = 6.0f; // arrowhead length; its width is the same
    float today_width = 2.0f;
    float grid_width = 1.0f;
    bool hatch_remaining = true;
    ChartPatternStyle hatch{ChartPatternKind::SlantedLines, 5.0f, 1.0f, 0.0f};
};

// Shapes in draw order for the layout. Bars and arrows outside the plot are skipped.
[[nodiscard]] std::vector<path::PathShape> gantt_shapes(const GanttLayout& layout,
                                                        const GanttStyle& style);

// A hash of the shape geometry and paint, equal for equal shape lists (the retained raster skips
// redrawing when it is unchanged).
[[nodiscard]] std::uint64_t gantt_shapes_hash(const std::vector<path::PathShape>& shapes) noexcept;

} // namespace tessera::ui::chart
