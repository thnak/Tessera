// SPDX-License-Identifier: MIT
//
// Point clustering and hexbin aggregation for the bubble map (docs/design/chart-map-family.md
// section 12): projected points in, bins out. Pure and deterministic: bins are ordered by row and
// column (never by hash order), members keep their input order, a bin's centre is the mean of its
// members and its value their sum. The lattice is a square grid or a pointy-top hexagon grid whose
// cell is `cell` pixels wide; a bin with fewer than `min_points` members is not merged, each
// member comes out alone, so a sparse map shows its points and a dense one shows counts. Dividing
// the cell by the camera zoom makes a click-to-zoom expand a cluster: the same points bin finer.

#pragma once

#include "tessera/rendering/path/path_model.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

enum class MapClusterShape : std::uint8_t { Grid, Hex };

[[nodiscard]] std::string_view map_cluster_shape_name(MapClusterShape shape) noexcept;
[[nodiscard]] bool map_cluster_shape_from_name(std::string_view name,
                                               MapClusterShape& out) noexcept;

struct MapClusterOptions {
    bool enabled = false;
    MapClusterShape shape = MapClusterShape::Grid;
    float cell = 48.0f;         // logical pixels across one cell at zoom 1
    std::size_t min_points = 2; // fewer members than this stay single
    float zoom = 1.0f; // the camera zoom the scene is built for (the raster keeps it current)
};

struct MapClusterPoint {
    rendering::path::PointF at;
    double value = 0.0;
};

struct MapCluster {
    rendering::path::PointF center; // mean of the members
    double sum = 0.0;
    std::int32_t col = 0; // lattice cell (hex: axial q and r)
    std::int32_t row = 0;
    std::vector<std::size_t> members; // indices into the input, ascending
};

// `scale` is the device scale of the text context. Points with a non-finite position are dropped.
// The result is ordered by (row, col), singles of a thin bin in input order within that bin.
[[nodiscard]] std::vector<MapCluster> map_cluster_points(std::span<const MapClusterPoint> points,
                                                         const MapClusterOptions& options,
                                                         float scale = 1.0f);

// The outline of the lattice cell a cluster sits in (4 or 6 corners), for drawing a density cell.
[[nodiscard]] std::vector<rendering::path::PointF>
map_cluster_cell_polygon(const MapCluster& cluster, const MapClusterOptions& options,
                         float scale = 1.0f);

} // namespace tessera::ui::chart
