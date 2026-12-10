// SPDX-License-Identifier: MIT
//
// The map chart family as one record and one scene (docs/design/chart-map-family.md section 9):
// choropleth, bubble and arc/route maps, each as a boundary map, a hex tile map or a pixel map.
// `MapSpec` is the plain-data form of the options object; `build_map_scene` turns it, a geometry
// pack and the drilldown state into a `MapScene` of items in raster pixels (region polygons,
// tiles, bubbles, arcs, markers), a legend, the breadcrumb and static text, with no rasterizer.
// The geometry units (chart_map_choropleth.hpp, chart_map_hex.hpp, chart_map_arc.hpp) own the
// maths, so the drawn marks, the hit test, the tooltip and the keyboard order agree by
// construction. A scene built without a text backend carries marks only.
// Direction: options.rtl mirrors the whole picture about the vertical axis.

#pragma once

#include "tessera/ui/chart/chart_heatmap.hpp"
#include "tessera/ui/chart/chart_map_arc.hpp"
#include "tessera/ui/chart/chart_map_choropleth.hpp"
#include "tessera/ui/chart/chart_map_cluster.hpp"
#include "tessera/ui/chart/chart_map_drill.hpp"
#include "tessera/ui/chart/chart_map_hex.hpp"
#include "tessera/ui/chart/chart_map_pack.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

enum class MapKind : std::uint8_t { Choropleth, Bubble, Arcs };
enum class MapLayout : std::uint8_t { Boundary, Hex, Pixel };

[[nodiscard]] std::string_view map_kind_name(MapKind kind) noexcept;
[[nodiscard]] std::optional<MapKind>
map_kind_from_name(std::string_view name) noexcept; // "routes" = arcs
[[nodiscard]] std::string_view map_layout_name(MapLayout layout) noexcept;
[[nodiscard]] std::optional<MapLayout> map_layout_from_name(std::string_view name) noexcept;
[[nodiscard]] std::optional<MapProjectionKind>
map_projection_from_name(std::string_view name) noexcept;

// One flow: an arc (or a route through `via`) between two places or regions, by key.
struct MapFlow {
    std::string from;
    std::string to;
    double value = 1.0;
    std::string name; // tooltip title; empty reads "from to to"
    bool straight = false;
    std::vector<MapLonLat> via;
};

struct MapOptions {
    bool dark = false;
    bool rtl = false;
    std::string title;
    bool tooltip = true;
    bool legend = true;
    bool data_labels = false; // region names on a boundary map, keys on a tile map
    ChartNumberFormat value_format;
    MapProjectionSpec projection;
    HeatmapScale scale;
    BubbleOptions bubble;
    MapClusterOptions cluster; // bubble maps: merge nearby places into counted bubbles
    float padding = 6.0f;
    float gap = 2.0f;
    bool fuzzy_join = false;
    MapLayout layout = MapLayout::Boundary;
    std::string tile_layout; // layout id; empty reads "<geometry>-hex" or "<geometry>-pixel"
    std::vector<rendering::path::Rgba8> colors; // [0]: bubbles and arcs; empty uses the theme
    ChartAnimationOptions animations = chart_animations_off();
    // arcs and routes
    bool straight_arcs = false;
    bool flow_beads = true; // animated beads along each arc; the only perpetual animation
    int beads = 3;
    double flow_period_ms = 3200.0;
    float flow_width_min = 1.5f;
    float flow_width_max = 5.0f;
    std::string flow_label = "Flow volume";
    // camera and drilldown
    bool zoom = true;
    float max_zoom = 8.0f;
    bool drilldown = true;
    // states
    bool loading = false;
    std::string loading_text = "Loading map";
    double loading_period_ms = 1200.0;
    bool no_data_enabled = true;
    std::string no_data_text = "No data";
};

struct MapSpec {
    MapKind kind = MapKind::Choropleth;
    std::string geometry = "isles"; // root geometry id in the pack
    std::string root_label;         // breadcrumb text of the root; empty reads the geometry id
    std::vector<MapDatum> data;     // by region key (or place key for bubbles)
    std::vector<MapFlow> flows;
    MapOptions options;
};

enum class MapItemKind : std::uint8_t { Region, Bubble, Arc, Marker };

struct MapItem {
    MapItemKind kind = MapItemKind::Region;
    std::size_t key = 0; // stable across updates (a hash of the id and kind)
    std::string id;      // region or place key; "from>to" for a flow
    std::string title;
    std::string value_text; // empty when there is no value
    rendering::path::Rgba8 fill;
    bool has_value = false;
    double value = 0.0;
    bool drillable = false;
    // Bubble: how many places it stands for (1 unless it is a cluster) and their ids, in order.
    std::size_t count = 1;
    std::vector<std::string> members;
    rendering::rhi::Rect rect; // bounds of the boundary shape (circle: its box)
    rendering::path::PointF center;
    float radius = 0.0f; // bubble and marker
    // Region: boundary polygons (ring 0 outer, then holes) and, with a tile layout, the cell.
    std::vector<std::vector<std::vector<rendering::path::PointF>>> polygons;
    std::vector<rendering::path::PointF> tile;
    rendering::path::PointF tile_center;
    rendering::rhi::Rect tile_rect;
    // Arc: the projected pieces, their total length and the stroke width.
    std::vector<std::vector<rendering::path::PointF>> pieces;
    double length = 0.0;
    float width = 0.0f;
    std::array<std::size_t, 4> nav{kMatrixNone, kMatrixNone, kMatrixNone, kMatrixNone}; // L R U D
};

struct MapLegendEntry {
    enum class Shape : std::uint8_t { Square, Circle, Line };
    rendering::rhi::Rect swatch;
    rendering::path::Rgba8 color;
    Shape shape = Shape::Square;
    std::string text;
    rendering::path::PointF text_at; // left edge and baseline
};

struct MapCrumb {
    rendering::rhi::Rect rect;
    std::string text;
    std::size_t index = 0; // breadcrumb index for MapDrillState::to_crumb
};

struct MapScene {
    MapKind kind = MapKind::Choropleth;
    rendering::rhi::Rect plot;
    std::vector<MapItem> items;
    std::vector<MapLegendEntry> legend;
    std::vector<MapCrumb> crumbs;     // empty at the root
    std::vector<ChartTextRun> labels; // title, crumbs, legend text: static
    std::vector<MatrixDiagnostic> diagnostics;
    bool tiles = false; // a tile layout is active (items carry cells)
    bool empty = false; // nothing to show: the no-data state
    bool loading = false;
    bool rtl = false;
    double min = 0.0;
    double max = 1.0;
    std::string geometry; // the geometry shown (after drilldown)
};

[[nodiscard]] std::size_t map_item_key(std::string_view id, MapItemKind kind) noexcept;

// Diagnostics of the spec without drawing: unknown geometry, join problems, unknown flow ends.
[[nodiscard]] std::vector<MatrixDiagnostic> validate_map_spec(const MapSpec& spec,
                                                              const MapPack& pack);

[[nodiscard]] MapScene build_map_scene(const MapSpec& spec, const MapPack& pack,
                                       const MapDrillState& drill, std::uint32_t width,
                                       std::uint32_t height, const ChartTextContext& text = {});

// The item under a point (raster pixels), or kMatrixNone. `tile_blend` is the morph position
// (0 boundary, 1 tile): the shape drawn at the half decides. Topmost first: markers, arcs,
// bubbles, then regions.
[[nodiscard]] std::size_t map_hit_test(const MapScene& scene, rendering::path::PointF point,
                                       float tile_blend = 0.0f);

[[nodiscard]] std::vector<std::string> map_tooltip_lines(const MapScene& scene, std::size_t item);
[[nodiscard]] std::string map_item_text(const MapScene& scene, std::size_t item);
// "Choropleth map of isles: Aldmoor 12, ..." (at most 40 entries, then "and N more").
[[nodiscard]] std::string describe_map(const MapSpec& spec, const MapPack& pack);

struct MapDataTable {
    std::vector<std::string> header;
    std::vector<std::vector<std::string>> rows;
};
[[nodiscard]] MapDataTable map_data_table(const MapSpec& spec, const MapPack& pack);

// The series colours and theme colours of a map.
[[nodiscard]] rendering::path::Rgba8 map_accent(const MapOptions& options) noexcept;
[[nodiscard]] rendering::path::Rgba8 map_background(bool dark) noexcept;
[[nodiscard]] rendering::path::Rgba8 map_outline(bool dark) noexcept;

} // namespace tessera::ui::chart
