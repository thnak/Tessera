// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/figure/flow_figure.hpp"

#include <cstddef>
#include <span>
#include <unordered_map>
#include <vector>

namespace tessera::ui::figure {

// Measures node labels and cue bubbles once at build time (flow_figure_build.cpp calls this so
// paint never measures or allocates). `node_index` maps authored node ids to positions in
// `out.nodes`; all cue targets were validated by the caller.
void measure_labels_and_cues(CompiledFlowFigure& out, const FlowFigureSpec& spec,
                             const std::unordered_map<FlowNodeId, std::size_t>& node_index,
                             const FlowFigureBuildOptions& options);

// Route geometry (flow_figure_routes.cpp): the portal points and segments each route kind
// compiles to. `curved_segments` returns move_to + one cubic_to between the same portals
// `orthogonal_points` bends at.
std::vector<rendering::path::PointF> orthogonal_points(const rendering::rhi::Rect& from,
                                                       const rendering::rhi::Rect& to);
std::vector<rendering::path::PointF> straight_points(const rendering::rhi::Rect& from,
                                                     const rendering::rhi::Rect& to);
std::vector<rendering::path::PathSegment> curved_segments(const rendering::rhi::Rect& from,
                                                          const rendering::rhi::Rect& to);
std::vector<rendering::path::PathSegment>
segments_from_points(std::span<const rendering::path::PointF> points);

} // namespace tessera::ui::figure
