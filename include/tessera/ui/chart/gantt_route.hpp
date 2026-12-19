// SPDX-License-Identifier: MIT
//
// Orthogonal routing of one Gantt dependency arrow between two bars (finish-to-start,
// start-to-start, finish-to-finish, start-to-finish). The route leaves the predecessor's anchor
// horizontally, runs vertically in a gutter and enters the successor's anchor horizontally, with an
// arrowhead direction at the end. Vertical runs that would cross the bar of a row in between are
// moved sideways past it, so a route never passes through a bar of another row. Pure geometry in
// plot pixels, y down.

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/chart/gantt_model.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::chart {

struct GanttRoute {
    std::uint32_t from = 0; // task indices
    std::uint32_t to = 0;
    GanttLinkKind kind = GanttLinkKind::FinishToStart;
    std::vector<tessera::rendering::path::PointF>
        points;               // at least two; consecutive points share x or y
    float arrow_dir_x = 1.0f; // unit direction of the last segment (the arrow points that way)
    bool critical = false;
    bool visible = true; // set by the layout: some part lies inside the plot width
};

struct GanttRouteContext {
    // The occupied rectangle of each row (a bar, a diamond or a group summary); a rectangle with a
    // non-positive width means the row has nothing to avoid.
    std::span<const tessera::rendering::rhi::Rect> blocks;
    float row_top = 0.0f; // y of row 0
    float row_height = 28.0f;
    float gap = 8.0f;    // horizontal run before a gutter and after it
    float margin = 3.0f; // clearance kept from a bar that is passed
};

// Routes one dependency; `from_row` and `to_row` index context.blocks and the rectangles are the
// two bars. The first point is the predecessor anchor, the last the successor anchor.
[[nodiscard]] GanttRoute
gantt_route_dependency(const GanttRouteContext& context, std::uint32_t from_row,
                       const tessera::rendering::rhi::Rect& from_rect, std::uint32_t to_row,
                       const tessera::rendering::rhi::Rect& to_rect, GanttLinkKind kind);

} // namespace tessera::ui::chart
