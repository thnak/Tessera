// SPDX-License-Identifier: MIT
//
// Hex tile maps (tilegrams) and pixel maps (docs/design/chart-map-family.md section 6). A layout is
// a table of cells keyed like the boundary geometry, so one dataset and one join serve both views.
// A cell sits at an offset coordinate; hexes are pointy-top with odd rows shifted half a cell
// right, squares use the same table with the shape set to Square (pixel map). The morph tween turns
// a region outline into its cell and back. Pure geometry, no clock.

#pragma once

#include "tessera/ui/chart/chart_heatmap.hpp"
#include "tessera/ui/chart/chart_map_geo.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {

inline constexpr std::string_view kMapLayout = "TESSERA_CHART_MAP_LAYOUT";

enum class MapCellShape : std::uint8_t { Hex, Square };

struct MapTileCell {
    std::string key; // the region key this cell stands for
    int col = 0;
    int row = 0;
};

struct MapTileLayout {
    std::string id;
    MapCellShape shape = MapCellShape::Hex;
    std::vector<MapTileCell> cells;
};

// Owns layouts by id (`register_layout`). A layout is rejected for an empty id, no cells, an empty
// or duplicate key, or two cells on one coordinate.
class MapTileLayoutRegistry {
public:
    [[nodiscard]] bool register_layout(MapTileLayout layout,
                                       std::vector<MatrixDiagnostic>* diagnostics = nullptr);
    [[nodiscard]] const MapTileLayout* find(std::string_view id) const noexcept;

private:
    std::vector<MapTileLayout> layouts_;
};

struct MapTileOptions {
    HeatmapScale scale;
    float padding = 4.0f;
    float gap = 2.0f; // space between neighbouring cells
    MapJoinOptions join;
};

struct MapTile {
    std::size_t cell = kMatrixNone; // index in the layout
    std::size_t datum = kMatrixNone;
    bool has_value = false;
    double value = 0.0;
    rendering::path::Rgba8 color;
    std::vector<rendering::path::PointF> polygon; // 6 points (hex) or 4 (square), clockwise
    rendering::path::PointF center;
};

struct MapTileMapLayout {
    std::vector<MapTile> tiles; // one per layout cell
    float cell_size = 0.0f;     // hex circumradius, or half the square side
    double min = 0.0;
    double max = 1.0;
    std::vector<MatrixDiagnostic> diagnostics;
};

// Fits the whole table inside `area` and colours each cell by its joined value. `keys` are the
// join keys: the layout's cell keys are matched against the data exactly like geometry regions.
[[nodiscard]] MapTileMapLayout layout_tile_map(const MapTileLayout& layout,
                                               const std::vector<MapDatum>& data,
                                               const MapTileOptions& options,
                                               const rendering::rhi::Rect& area);

[[nodiscard]] std::size_t tile_map_cell_at(const MapTileMapLayout& layout,
                                           rendering::path::PointF point) noexcept;

// The cell polygon at an offset coordinate for a given size and origin (centre of cell 0,0).
[[nodiscard]] std::vector<rendering::path::PointF>
map_cell_polygon(MapCellShape shape, int col, int row, float size, rendering::path::PointF origin);

// The six or four-point cell centre for an offset coordinate (same convention as the polygon).
[[nodiscard]] rendering::path::PointF map_cell_center(MapCellShape shape, int col, int row,
                                                      float size,
                                                      rendering::path::PointF origin) noexcept;

// Resamples a closed ring to exactly `count` points evenly spaced by arc length, starting at its
// first point. A ring with fewer than two distinct points gives `count` copies of its first point.
[[nodiscard]] std::vector<rendering::path::PointF>
map_resample_ring(std::span<const rendering::path::PointF> ring, std::size_t count);

// The morph between two outlines at t in [0, 1] (clamped): both are resampled to `count` points,
// the second is rotated to the start index that minimises the summed distance (so the shapes do
// not twist), then the points are mixed. t == 0 gives the first outline, t == 1 the second.
[[nodiscard]] std::vector<rendering::path::PointF>
map_morph_ring(std::span<const rendering::path::PointF> from,
               std::span<const rendering::path::PointF> to, double t, std::size_t count = 64);

} // namespace tessera::ui::chart
