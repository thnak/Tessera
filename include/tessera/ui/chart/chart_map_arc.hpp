// SPDX-License-Identifier: MIT
//
// Arcs and routes for the map chart family (docs/design/chart-map-family.md section 5):
// great-circle resampling, the straight option, antimeridian cutting, projection of a polyline that
// breaks where points are hidden, and flow beads. Pure geometry, deterministic, allocation only in
// the returned vectors.

#pragma once

#include "tessera/ui/chart/chart_map_projection.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace tessera::ui::chart {

struct MapArcOptions {
    bool straight = false; // interpolate longitude and latitude linearly instead of the geodesic
    double max_step_deg = 2.0;     // largest angular step between samples; clamped to [0.05, 30]
    std::size_t max_points = 4096; // hard cap on the samples of one arc
};

// One path split into pieces at the antimeridian: no piece jumps more than 180 degrees of
// longitude, and a cut ends the piece on +-180 and starts the next on the other side at the same
// latitude. A path with fewer than two points gives no pieces.
using MapPolylineSet = std::vector<std::vector<MapLonLat>>;

// The great-circle (or straight) arc from a to b, endpoints included, cut at the antimeridian.
[[nodiscard]] MapPolylineSet map_arc(MapLonLat a, MapLonLat b, const MapArcOptions& options = {});

// A route through `vertices`: consecutive arcs joined, then cut once. One vertex gives no pieces.
[[nodiscard]] MapPolylineSet map_route(std::span<const MapLonLat> vertices,
                                       const MapArcOptions& options = {});

// Great-circle distance in degrees of arc between two points.
[[nodiscard]] double map_angular_distance_deg(MapLonLat a, MapLonLat b) noexcept;

// Projects every piece; a piece splits where a point does not project (the far side of the globe),
// and pieces shorter than two points are dropped.
[[nodiscard]] std::vector<std::vector<rendering::path::PointF>>
map_project_polylines(const MapProjectionSpec& spec, const MapTransform& transform,
                      const MapPolylineSet& pieces);

// Total pixel length of a polyline.
[[nodiscard]] double map_polyline_length(std::span<const rendering::path::PointF> line) noexcept;

// The point at `distance` pixels along the polyline (clamped to its ends); an empty line gives
// the origin.
[[nodiscard]] rendering::path::PointF
map_polyline_point_at(std::span<const rendering::path::PointF> line, double distance) noexcept;

// `count` beads spread evenly along the line and shifted by `phase` (a fraction of the spacing,
// any real number, wrapped). With `reduced_motion` the phase is ignored: beads sit at their rest
// positions and a caller needs no animation loop (idle zero wake).
[[nodiscard]] std::vector<rendering::path::PointF>
map_flow_beads(std::span<const rendering::path::PointF> line, std::size_t count, double phase,
               bool reduced_motion);

} // namespace tessera::ui::chart
