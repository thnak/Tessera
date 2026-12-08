// SPDX-License-Identifier: MIT
//
// Choropleth and bubble map layout (docs/design/chart-map-family.md section 4). Pure geometry: a
// geometry, joined data, a projection and a colour scale in; per-region pixel polygons, fills,
// centroids, bubble radii, hit testing, keyboard order and the accessible data table out. The
// colour scale is the heatmap scale (sequential or ranges) so legends and no-data colours agree.

#pragma once

#include "tessera/ui/chart/chart_heatmap.hpp"
#include "tessera/ui/chart/chart_map_geo.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace tessera::ui::chart {

struct ChoroplethOptions {
    MapProjectionSpec projection;
    HeatmapScale scale;
    float padding = 4.0f;
    MapJoinOptions join;
};

struct ChoroplethRegion {
    std::size_t region = kMatrixNone; // index in the geometry
    std::size_t datum = kMatrixNone;  // joined datum, or kMatrixNone
    bool has_value = false;
    double value = 0.0;
    float t = 0.0f;                  // position on the sequential scale
    std::size_t range = kMatrixNone; // matching range when the scale uses ranges
    rendering::path::Rgba8 color;
    // Projected polygons: rings[0] is the outer boundary, the rest are holes. Regions that are
    // entirely hidden (far side of a globe) have none.
    std::vector<std::vector<std::vector<rendering::path::PointF>>> polygons;
    rendering::path::PointF centroid; // of the largest visible polygon
    rendering::rhi::Rect bounds;
    bool visible = false;
};

struct ChoroplethLayout {
    std::vector<ChoroplethRegion> regions; // one per geometry region, in geometry order
    MapTransform transform;
    MapProjectionSpec projection;
    double min = 0.0; // the scale extent used
    double max = 1.0;
    std::vector<MatrixDiagnostic> diagnostics;
};

[[nodiscard]] ChoroplethLayout layout_choropleth(const MapGeometry& geometry,
                                                 const std::vector<MapDatum>& data,
                                                 const ChoroplethOptions& options,
                                                 const rendering::rhi::Rect& area);

// The region under a point (pixels), or kMatrixNone. Holes are respected; later regions win where
// outlines overlap.
[[nodiscard]] std::size_t choropleth_region_at(const ChoroplethLayout& layout,
                                               rendering::path::PointF point) noexcept;

enum class MapNavDirection : std::uint8_t { Left, Right, Up, Down, Next, Previous };

// Keyboard navigation between visible regions. Arrow keys move to the nearest region centroid in
// that direction; Next/Previous walk reading order (top to bottom, then left to right). From
// kMatrixNone the first visible region in reading order is returned. Stays put when there is no
// region in that direction; kMatrixNone only when no region is visible.
[[nodiscard]] std::size_t choropleth_navigate(const ChoroplethLayout& layout, std::size_t from,
                                              MapNavDirection direction) noexcept;

struct MapBubble {
    std::size_t region = kMatrixNone;
    rendering::path::PointF center;
    float radius = 0.0f;
    double value = 0.0;
};

struct BubbleOptions {
    float max_radius = 24.0f; // the radius of the largest value
    float min_radius = 2.0f;  // the radius floor for any positive value
};

// Bubbles for the joined regions with a positive value. Area is proportional to the value (radius
// is the square root), scaled so the largest value gets max_radius; a value that would fall below
// min_radius is raised to it. Output is largest first so small bubbles draw on top.
[[nodiscard]] std::vector<MapBubble> layout_map_bubbles(const ChoroplethLayout& layout,
                                                        const BubbleOptions& options = {});

struct MapTableRow {
    std::string name;
    std::string key;
    std::string value; // "" for a region with no data
};

// The data-table fallback for assistive technology: one row per region, sorted by name (byte
// order), values in a fixed locale-free format.
[[nodiscard]] std::vector<MapTableRow> choropleth_table(const MapGeometry& geometry,
                                                        const ChoroplethLayout& layout);

} // namespace tessera::ui::chart
