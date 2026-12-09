// SPDX-License-Identifier: MIT
//
// build_map_scene: the regions, tiles and bubbles of a map, then the flows and the chrome.

#include "chart_map_internal.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

std::vector<MatrixDiagnostic> validate_map_spec(const MapSpec& spec, const MapPack& pack) {
    std::vector<MatrixDiagnostic> out;
    const MapGeometry* geometry = pack.geometries.find(spec.geometry);
    if (geometry == nullptr) {
        out.push_back({kMapGeometry, "geometry", "unknown geometry `" + spec.geometry + "`"});
        return out;
    }
    if (spec.kind != MapKind::Arcs) {
        std::vector<MapDatum> region_data;
        for (const MapDatum& d : spec.data) {
            if (spec.kind == MapKind::Bubble && map_region_index(*geometry, d.key) == kMatrixNone &&
                pack.place(d.key) != nullptr) {
                continue;
            }
            region_data.push_back(d);
        }
        MapJoinOptions join;
        join.fuzzy = spec.options.fuzzy_join;
        for (MatrixDiagnostic& d : map_join(*geometry, region_data, join).diagnostics) {
            out.push_back(std::move(d));
        }
    }
    for (std::size_t i = 0; i < spec.flows.size(); ++i) {
        for (const std::string* end : {&spec.flows[i].from, &spec.flows[i].to}) {
            if (pack.place(*end) == nullptr && map_region_index(*geometry, *end) == kMatrixNone) {
                out.push_back({kMapJoinUnmatched, "flows[" + std::to_string(i) + "]",
                               "unknown flow end `" + *end + "`"});
            }
        }
    }
    return out;
}

MapScene build_map_scene(const MapSpec& spec, const MapPack& pack, const MapDrillState& drill,
                         std::uint32_t width, std::uint32_t height, const ChartTextContext& text) {
    using namespace map_detail;
    const MapOptions& o = spec.options;
    MapScene scene;
    scene.kind = spec.kind;
    scene.rtl = o.rtl;
    scene.loading = o.loading;
    scene.geometry = drill.current_geometry();
    const float w = static_cast<float>(width);
    const float h = static_cast<float>(height);
    scene.plot = Rect{0, 0, w, h};
    const MapGeometry* geom = pack.geometries.find(scene.geometry);
    if (geom == nullptr) {
        scene.diagnostics.push_back(
            {kMapGeometry, "geometry", "unknown geometry `" + scene.geometry + "`"});
        scene.empty = o.no_data_enabled;
        return scene;
    }
    Ctx c{spec, pack, text, width, height, companion_text_palette(o.dark)};
    const float s = c.s();
    float top = 0.0f;
    place_title_and_crumbs(c, scene, drill, top);
    const bool want_legend = o.legend && c.has_text() && !o.loading;
    const float bottom = want_legend ? legend_height(c) : kInset * s;
    scene.plot = Rect{kInset * s, top + kInset * s * 0.5f, std::max(0.0f, w - 2 * kInset * s),
                      std::max(0.0f, h - top - bottom - kInset * s * 0.5f)};

    std::vector<MapDatum> region_data;
    std::vector<MapDatum> place_data;
    if (spec.kind != MapKind::Arcs) {
        for (const MapDatum& d : spec.data) {
            const bool place = spec.kind == MapKind::Bubble &&
                               map_region_index(*geom, d.key) == kMatrixNone &&
                               pack.place(d.key) != nullptr;
            (place ? place_data : region_data).push_back(d);
        }
    }
    ChoroplethOptions co;
    co.projection = o.projection;
    co.scale = o.scale;
    co.padding = o.padding * s;
    co.join.fuzzy = o.fuzzy_join;
    const ChoroplethLayout layout = layout_choropleth(*geom, region_data, co, scene.plot);
    for (const MatrixDiagnostic& d : layout.diagnostics) {
        scene.diagnostics.push_back(d);
    }
    scene.min = layout.min;
    scene.max = layout.max;

    MapTileMapLayout tiles;
    const MapTileLayout* tile_layout = nullptr;
    std::unordered_map<std::string, std::size_t> tile_of_key;
    if (spec.kind != MapKind::Arcs && o.layout != MapLayout::Boundary) {
        const std::string id = !o.tile_layout.empty()
                                   ? o.tile_layout
                                   : geom->id + (o.layout == MapLayout::Hex ? "-hex" : "-pixel");
        tile_layout = pack.layouts.find(id);
        if (tile_layout != nullptr) {
            MapTileOptions to;
            to.scale = o.scale;
            to.padding = o.padding * s;
            to.gap = o.gap * s;
            to.join.fuzzy = o.fuzzy_join;
            tiles = layout_tile_map(*tile_layout, region_data, to, scene.plot);
            scene.tiles = true;
            for (std::size_t t = 0; t < tiles.tiles.size(); ++t) {
                tile_of_key[tile_layout->cells[tiles.tiles[t].cell].key] = t;
            }
        }
    }

    const bool colored = spec.kind == MapKind::Choropleth;
    bool any_value = false;
    double vmax = 0.0;
    for (const ChoroplethRegion& cr : layout.regions) {
        const MapRegion& region = geom->regions[cr.region];
        MapItem it;
        it.kind = MapItemKind::Region;
        it.id = region.key;
        it.key = map_item_key(it.id, it.kind);
        it.title = region.name;
        it.has_value = cr.has_value;
        it.value = cr.value;
        it.value_text = cr.has_value ? c.number(cr.value) : std::string{};
        it.fill = colored && !o.loading ? cr.color : neutral_fill(o.dark);
        it.drillable = o.drilldown && !region.child_geometry.empty() &&
                       pack.geometries.find(region.child_geometry) != nullptr;
        it.rect = cr.bounds;
        it.center = cr.centroid;
        it.polygons = cr.polygons;
        const auto tile = tile_of_key.find(region.key);
        if (tile != tile_of_key.end()) {
            const MapTile& t = tiles.tiles[tile->second];
            it.tile = t.polygon;
            it.tile_center = t.center;
            it.tile_rect = bounds_of(t.polygon);
        }
        if (!cr.visible && it.tile.empty()) {
            continue;
        }
        any_value = any_value || cr.has_value;
        if (cr.has_value && cr.value > vmax) {
            vmax = cr.value;
        }
        scene.items.push_back(std::move(it));
    }

    double bubble_max = 0.0;
    if (spec.kind == MapKind::Bubble) {
        std::vector<MapItem> bubbles;
        for (const MapItem& r : scene.items) {
            if (r.has_value && r.value > 0.0) {
                MapItem b;
                b.kind = MapItemKind::Bubble;
                b.id = r.id;
                b.title = r.title;
                b.has_value = true;
                b.value = r.value;
                b.value_text = r.value_text;
                b.center = scene.tiles && !r.tile.empty() ? r.tile_center : r.center;
                bubbles.push_back(std::move(b));
            }
        }
        for (const MapDatum& d : place_data) {
            const MapPlace* place = pack.place(d.key);
            const auto xy = map_project(o.projection, place->at);
            if (!xy.has_value() || !std::isfinite(d.value) || d.value <= 0.0) {
                continue;
            }
            MapItem b;
            b.kind = MapItemKind::Bubble;
            b.id = place->key;
            b.title = place->name;
            b.has_value = true;
            b.value = d.value;
            b.value_text = c.number(d.value);
            b.center = layout.transform.apply(*xy);
            bubbles.push_back(std::move(b));
        }
        for (const MapItem& b : bubbles) {
            bubble_max = std::max(bubble_max, b.value);
        }
        const float rmax = o.bubble.max_radius * s;
        const float rmin = o.bubble.min_radius * s;
        const path::Rgba8 accent = map_accent(o);
        for (MapItem& b : bubbles) {
            b.radius = std::max(rmin, rmax * static_cast<float>(std::sqrt(b.value / bubble_max)));
            b.key = map_item_key(b.id, b.kind);
            b.fill = {accent.r, accent.g, accent.b, 190};
            b.rect = {b.center.x - b.radius, b.center.y - b.radius, 2 * b.radius, 2 * b.radius};
        }
        std::stable_sort(bubbles.begin(), bubbles.end(),
                         [](const MapItem& a, const MapItem& b) { return a.value > b.value; });
        for (MapItem& b : bubbles) {
            scene.items.push_back(std::move(b));
        }
        any_value = !bubbles.empty();
    }
    if (spec.kind == MapKind::Arcs) {
        build_flows(c, scene, *geom, layout.transform);
        any_value = std::any_of(scene.items.begin(), scene.items.end(),
                                [](const MapItem& i) { return i.kind == MapItemKind::Arc; });
    }
    scene.empty = !o.loading && o.no_data_enabled && !any_value;
    if (want_legend && !scene.empty) {
        place_legend(c, scene, scene.plot.bottom() + 6.0f * s, bubble_max);
    }
    link_neighbours(scene);
    if (o.rtl) {
        mirror_scene(scene, w);
    }
    return scene;
}

} // namespace tessera::ui::chart
