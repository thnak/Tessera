// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/paint/paint_sink.hpp"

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
// Orthogonal route with one-step automatic avoidance (ADR-135 slice 26): the dominant-axis
// portals unless a third node's interior blocks the route, then the other axis' portals;
// the dominant route is kept when both are blocked. `obstacles` are all node boxes and the
// two indices are the edge's own endpoints (never treated as blockers).
std::vector<rendering::path::PointF>
orthogonal_points_avoiding(const rendering::rhi::Rect& from, const rendering::rhi::Rect& to,
                           std::span<const rendering::rhi::Rect> obstacles, std::size_t from_index,
                           std::size_t to_index);
std::vector<rendering::path::PointF> straight_points(const rendering::rhi::Rect& from,
                                                     const rendering::rhi::Rect& to);
std::vector<rendering::path::PathSegment>
smooth_waypoint_segments(std::span<const rendering::path::PointF> points);
std::vector<rendering::path::PathSegment> curved_segments(const rendering::rhi::Rect& from,
                                                          const rendering::rhi::Rect& to);
std::vector<rendering::path::PathSegment>
segments_from_points(std::span<const rendering::path::PointF> points);

// Edge stroke stamping (flow_figure_strokes.cpp): the muted full track and the revealed
// prefix, walking the build-time flattened polylines allocation-free. `scale` is the view
// transform scale; dash legs come from the edge spec (solid unless both are positive).
// Rect intersection shared by the painter and the stroke stamping (moved here when the
// stamping split out): empty when the rects do not overlap, so stamps that wholly miss the
// slot are skipped instead of leaking into neighbour paint-cache pixels.
[[nodiscard]] rendering::rhi::Rect intersect_rects(rendering::rhi::Rect lhs,
                                                   rendering::rhi::Rect rhs) noexcept;

void draw_flow_edge_full(paint::PaintSink& sink, const CompiledEdge& edge,
                         const rendering::rhi::Rect& origin, float scale,
                         rendering::rhi::Color color, float stroke_width) noexcept;
void draw_flow_edge_prefix(paint::PaintSink& sink, const CompiledEdge& edge, double progress,
                           const rendering::rhi::Rect& origin, float scale,
                           rendering::rhi::Color color, float stroke_width) noexcept;

} // namespace tessera::ui::figure
