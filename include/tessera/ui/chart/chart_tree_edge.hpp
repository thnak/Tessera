// SPDX-License-Identifier: MIT
//
// Edge routing of TreeChart (docs/design/chart-companion-types.md section 3): the connector from a
// parent node's rect to a child's, as a path shape in the same coordinates as the layout rects.
// Straight is one line, Curved a cubic with its control points on the level midline (tangent to the
// depth axis at both ends), Orthogonal an elbow through a bus line between the levels. The path is
// open and unstyled; the caller strokes it (width, colour, dash from the stroke features).

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/chart/chart_tree_layout.hpp"

#include <cstdint>
#include <utility>

namespace tessera::ui::chart {

enum class TreeEdgeStyle : std::uint8_t { Straight, Curved, Orthogonal };

struct TreeEdgeOptions {
    TreeEdgeStyle style = TreeEdgeStyle::Curved;
    TreeDirection direction = TreeDirection::TopToBottom;
    // Where the curve midline or the orthogonal bus sits between the two anchors, 0 at the parent
    // and 1 at the child. A caller that wants one shared bus per level derives it from the level
    // gap and passes it here.
    float bus_ratio = 0.5f;
};

// The point on the parent side facing the children and the one on the child side facing the parent
// (centre of the edge of the rect), per direction.
[[nodiscard]] std::pair<rendering::path::PointF, rendering::path::PointF>
tree_edge_anchors(const rendering::rhi::Rect& parent, const rendering::rhi::Rect& child,
                  TreeDirection direction) noexcept;

[[nodiscard]] rendering::path::Path route_tree_edge(const rendering::rhi::Rect& parent,
                                                    const rendering::rhi::Rect& child,
                                                    const TreeEdgeOptions& options = {});

} // namespace tessera::ui::chart
