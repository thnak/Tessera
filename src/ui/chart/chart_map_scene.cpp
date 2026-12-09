// SPDX-License-Identifier: MIT
//
// Scene of the map chart family: names, join, regions, tiles and bubbles, hit testing, keyboard
// neighbours and the mirror for right-to-left. Arcs, the legend and the text are in
// chart_map_scene_flow.cpp and chart_map_scene_chrome.cpp.

#include "chart_map_internal.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

std::string_view map_kind_name(MapKind kind) noexcept {
    switch (kind) {
    case MapKind::Choropleth:
        return "choropleth";
    case MapKind::Bubble:
        return "bubbleMap";
    case MapKind::Arcs:
        return "arcs";
    }
    return "choropleth";
}

std::optional<MapKind> map_kind_from_name(std::string_view name) noexcept {
    if (name == "routes") {
        return MapKind::Arcs;
    }
    for (MapKind k : {MapKind::Choropleth, MapKind::Bubble, MapKind::Arcs}) {
        if (map_kind_name(k) == name) {
            return k;
        }
    }
    return std::nullopt;
}

std::string_view map_layout_name(MapLayout layout) noexcept {
    switch (layout) {
    case MapLayout::Boundary:
        return "boundary";
    case MapLayout::Hex:
        return "hex";
    case MapLayout::Pixel:
        return "pixel";
    }
    return "boundary";
}

std::optional<MapLayout> map_layout_from_name(std::string_view name) noexcept {
    for (MapLayout l : {MapLayout::Boundary, MapLayout::Hex, MapLayout::Pixel}) {
        if (map_layout_name(l) == name) {
            return l;
        }
    }
    return std::nullopt;
}

std::optional<MapProjectionKind> map_projection_from_name(std::string_view name) noexcept {
    if (name == "mercator") {
        return MapProjectionKind::Mercator;
    }
    if (name == "equirectangular") {
        return MapProjectionKind::Equirectangular;
    }
    if (name == "equalArea") {
        return MapProjectionKind::EqualArea;
    }
    if (name == "albers") {
        return MapProjectionKind::Albers;
    }
    if (name == "orthographic" || name == "globe") {
        return MapProjectionKind::Orthographic;
    }
    return std::nullopt;
}

std::size_t map_item_key(std::string_view id, MapItemKind kind) noexcept {
    std::uint64_t h = 1469598103934665603ULL ^ static_cast<std::uint64_t>(kind);
    for (const char c : id) {
        h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
    }
    return static_cast<std::size_t>(h);
}

path::Rgba8 map_accent(const MapOptions& o) noexcept {
    if (!o.colors.empty()) {
        return o.colors.front();
    }
    return o.dark ? path::Rgba8{96, 155, 245, 255} : path::Rgba8{58, 117, 209, 255};
}
path::Rgba8 map_background(bool dark) noexcept {
    return dark ? path::Rgba8{18, 22, 30, 255} : path::Rgba8{255, 255, 255, 255};
}
path::Rgba8 map_outline(bool dark) noexcept {
    return dark ? path::Rgba8{18, 22, 30, 255} : path::Rgba8{255, 255, 255, 255};
}

namespace map_detail {

path::Rgba8 neutral_fill(bool dark) noexcept {
    return dark ? path::Rgba8{52, 62, 80, 255} : path::Rgba8{222, 228, 238, 255};
}

namespace {

bool in_ring(const std::vector<path::PointF>& ring, path::PointF pt) noexcept {
    bool inside = false;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const path::PointF& a = ring[i];
        const path::PointF& b = ring[j];
        if ((a.y > pt.y) != (b.y > pt.y) && pt.x < (static_cast<double>(b.x) - a.x) * (pt.y - a.y) /
                                                           (static_cast<double>(b.y) - a.y) +
                                                       a.x) {
            inside = !inside;
        }
    }
    return inside;
}

} // namespace

bool point_in_ring(const std::vector<path::PointF>& ring, path::PointF p) noexcept {
    return ring.size() >= 3 && in_ring(ring, p);
}

double distance_to_segment(path::PointF p, path::PointF a, path::PointF b) noexcept {
    const double dx = static_cast<double>(b.x) - a.x;
    const double dy = static_cast<double>(b.y) - a.y;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

Rect bounds_of(const std::vector<path::PointF>& pts) noexcept {
    if (pts.empty()) {
        return {};
    }
    float lx = pts[0].x, hx = lx, ly = pts[0].y, hy = ly;
    for (const path::PointF& p : pts) {
        lx = std::min(lx, p.x);
        hx = std::max(hx, p.x);
        ly = std::min(ly, p.y);
        hy = std::max(hy, p.y);
    }
    return {lx, ly, hx - lx, hy - ly};
}

void link_neighbours(MapScene& scene) {
    std::vector<std::size_t> idx;
    const MapItemKind want = scene.kind == MapKind::Arcs     ? MapItemKind::Arc
                             : scene.kind == MapKind::Bubble ? MapItemKind::Bubble
                                                             : MapItemKind::Region;
    for (std::size_t i = 0; i < scene.items.size(); ++i) {
        if (scene.items[i].kind == want) {
            idx.push_back(i);
        }
    }
    if (idx.size() > 2000) {
        return;
    }
    const auto at = [&](std::size_t i) {
        const MapItem& it = scene.items[i];
        return scene.tiles && it.kind == MapItemKind::Region && !it.tile.empty() ? it.tile_center
                                                                                 : it.center;
    };
    // L R U D as unit vectors on screen.
    const double dirs[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (const std::size_t i : idx) {
        for (int d = 0; d < 4; ++d) {
            double best = 1e30;
            std::size_t pick = kMatrixNone;
            for (const std::size_t j : idx) {
                if (j == i) {
                    continue;
                }
                const double dx = static_cast<double>(at(j).x) - at(i).x;
                const double dy = static_cast<double>(at(j).y) - at(i).y;
                const double along = dx * dirs[d][0] + dy * dirs[d][1];
                const double across = std::fabs(dx * dirs[d][1] - dy * dirs[d][0]);
                if (along <= 0.5 || across > along * 2.0) {
                    continue;
                }
                const double score = along + 2.0 * across;
                if (score < best) {
                    best = score;
                    pick = j;
                }
            }
            scene.items[i].nav[static_cast<std::size_t>(d)] = pick;
        }
    }
}

void mirror_scene(MapScene& scene, float width) {
    const auto mx = [width](float x) { return width - x; };
    const auto mrect = [&](Rect& r) { r.x = mx(r.x + r.width); };
    const auto mpt = [&](path::PointF& p) { p.x = mx(p.x); };
    for (MapItem& it : scene.items) {
        mrect(it.rect);
        mrect(it.tile_rect);
        mpt(it.center);
        mpt(it.tile_center);
        for (auto& poly : it.polygons) {
            for (auto& ring : poly) {
                for (path::PointF& p : ring) {
                    mpt(p);
                }
            }
        }
        for (path::PointF& p : it.tile) {
            mpt(p);
        }
        for (auto& piece : it.pieces) {
            for (path::PointF& p : piece) {
                mpt(p);
            }
        }
        std::swap(it.nav[0], it.nav[1]);
    }
    for (MapLegendEntry& e : scene.legend) {
        mrect(e.swatch);
        e.text_at.x = mx(e.text_at.x);
    }
    for (MapCrumb& c : scene.crumbs) {
        mrect(c.rect);
    }
    for (ChartTextRun& r : scene.labels) {
        r.x = mx(r.x);
        if (r.anchor == ChartTextAnchor::Start) {
            r.anchor = ChartTextAnchor::End;
        } else if (r.anchor == ChartTextAnchor::End) {
            r.anchor = ChartTextAnchor::Start;
        }
    }
    mrect(scene.plot);
}

} // namespace map_detail

std::size_t map_hit_test(const MapScene& scene, path::PointF point, float tile_blend) {
    using map_detail::distance_to_segment;
    for (std::size_t n = scene.items.size(); n-- > 0;) {
        const MapItem& it = scene.items[n];
        switch (it.kind) {
        case MapItemKind::Marker:
        case MapItemKind::Bubble:
            if (std::hypot(point.x - it.center.x, point.y - it.center.y) <=
                it.radius + (it.kind == MapItemKind::Marker ? 3.0f : 0.0f)) {
                return n;
            }
            break;
        case MapItemKind::Arc:
            for (const auto& piece : it.pieces) {
                for (std::size_t i = 1; i < piece.size(); ++i) {
                    if (distance_to_segment(point, piece[i - 1], piece[i]) <=
                        it.width * 0.5 + 3.0) {
                        return n;
                    }
                }
            }
            break;
        case MapItemKind::Region:
            if (scene.tiles && tile_blend >= 0.5f) {
                if (map_detail::point_in_ring(it.tile, point)) {
                    return n;
                }
                break;
            }
            for (const auto& poly : it.polygons) {
                if (poly.empty() || !map_detail::point_in_ring(poly[0], point)) {
                    continue;
                }
                bool hole = false;
                for (std::size_t r = 1; r < poly.size(); ++r) {
                    hole = hole || map_detail::point_in_ring(poly[r], point);
                }
                if (!hole) {
                    return n;
                }
            }
            break;
        }
    }
    return kMatrixNone;
}

} // namespace tessera::ui::chart
