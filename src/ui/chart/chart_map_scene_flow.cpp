// SPDX-License-Identifier: MIT
//
// Flow items of an arcs map: great-circle or straight arcs and routes through vertices, projected
// and split where the globe hides them, plus an endpoint marker per distinct end.

#include "chart_map_internal.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart::map_detail {

namespace {

struct End {
    MapLonLat at;
    std::string id;
    std::string name;
    bool place = false;
};

bool resolve(const Ctx& c, const MapGeometry& geometry, const std::string& key, End& out) {
    if (const MapPlace* p = c.pack.place(key)) {
        out = {p->at, p->key, p->name, true};
        return true;
    }
    const std::size_t r = map_region_index(geometry, key);
    if (r == kMatrixNone) {
        return false;
    }
    out = {map_region_center(geometry.regions[r]), key, geometry.regions[r].name, false};
    return true;
}

} // namespace

void build_flows(const Ctx& c, MapScene& scene, const MapGeometry& geometry,
                 const MapTransform& transform) {
    const MapOptions& o = c.spec.options;
    double vmax = 0.0;
    for (const MapFlow& f : c.spec.flows) {
        if (std::isfinite(f.value) && f.value > vmax) {
            vmax = f.value;
        }
    }
    const path::Rgba8 accent = map_accent(o);
    std::vector<MapItem> markers;
    for (std::size_t i = 0; i < c.spec.flows.size(); ++i) {
        const MapFlow& f = c.spec.flows[i];
        End a;
        End b;
        if (!resolve(c, geometry, f.from, a) || !resolve(c, geometry, f.to, b)) {
            scene.diagnostics.push_back(
                {kMapJoinUnmatched, "flows[" + std::to_string(i) + "]", "unknown flow end"});
            continue;
        }
        if (!std::isfinite(f.value) || f.value < 0.0) {
            scene.diagnostics.push_back(
                {kMapValue, "flows[" + std::to_string(i) + "].value", "flow value is not finite"});
            continue;
        }
        MapArcOptions ao;
        ao.straight = f.straight || o.straight_arcs;
        std::vector<MapLonLat> vertices{a.at};
        vertices.insert(vertices.end(), f.via.begin(), f.via.end());
        vertices.push_back(b.at);
        MapPolylineSet geo =
            vertices.size() == 2 ? map_arc(a.at, b.at, ao) : map_route(vertices, ao);
        // A cut ends on +180, which the projection wraps to -180: stay just inside the edge so the
        // piece does not jump across the picture.
        for (auto& piece : geo) {
            for (MapLonLat& p : piece) {
                p.lon = std::min(p.lon, 180.0 - 1e-6);
            }
        }
        MapItem it;
        it.kind = MapItemKind::Arc;
        it.id = f.from + ">" + f.to;
        it.key = map_item_key(it.id + "#" + std::to_string(i), it.kind);
        it.title = f.name.empty() ? a.name + " to " + b.name : f.name;
        it.has_value = true;
        it.value = f.value;
        it.value_text = c.number(f.value);
        it.pieces = map_project_polylines(o.projection, transform, geo);
        for (const auto& piece : it.pieces) {
            it.length += map_polyline_length(piece);
        }
        if (it.pieces.empty()) {
            continue;
        }
        const double t = vmax > 0.0 ? std::sqrt(f.value / vmax) : 0.5;
        it.width =
            (o.flow_width_min + (o.flow_width_max - o.flow_width_min) * static_cast<float>(t)) *
            c.s();
        it.fill = {accent.r, accent.g, accent.b, 215};
        std::vector<path::PointF> all;
        for (const auto& piece : it.pieces) {
            all.insert(all.end(), piece.begin(), piece.end());
        }
        it.rect = bounds_of(all);
        const auto& longest =
            *std::max_element(it.pieces.begin(), it.pieces.end(), [](const auto& x, const auto& y) {
                return map_polyline_length(x) < map_polyline_length(y);
            });
        it.center = map_polyline_point_at(longest, map_polyline_length(longest) * 0.5);
        scene.items.push_back(std::move(it));
        for (const End* e : {&a, &b}) {
            const auto xy = map_project(o.projection, e->at);
            if (!xy.has_value()) {
                continue;
            }
            const std::string id = e->id;
            if (std::any_of(markers.begin(), markers.end(),
                            [&](const MapItem& m) { return m.id == id; })) {
                continue;
            }
            MapItem m;
            m.kind = MapItemKind::Marker;
            m.id = id;
            m.key = map_item_key(id, m.kind);
            m.title = e->name;
            m.center = transform.apply(*xy);
            m.radius = 3.5f * c.s();
            m.fill = o.dark ? path::Rgba8{240, 244, 250, 255} : path::Rgba8{28, 36, 52, 255};
            m.rect = {m.center.x - m.radius, m.center.y - m.radius, 2 * m.radius, 2 * m.radius};
            markers.push_back(std::move(m));
        }
    }
    for (MapItem& m : markers) {
        scene.items.push_back(std::move(m));
    }
}

} // namespace tessera::ui::chart::map_detail
