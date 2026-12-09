// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_map_pack.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace tessera::ui::chart {

namespace {

struct Quad {
    MapLonLat p[4]; // clockwise from the north-west corner
};

MapLonLat lerp(MapLonLat a, MapLonLat b, double t) {
    return {a.lon + (b.lon - a.lon) * t, a.lat + (b.lat - a.lat) * t};
}

MapLonLat bilinear(const Quad& q, double u, double v) {
    return lerp(lerp(q.p[0], q.p[1], u), lerp(q.p[3], q.p[2], u), v);
}

MapRegion quad_region(std::string key, std::string name, const Quad& q) {
    MapRegion r;
    r.key = std::move(key);
    r.name = std::move(name);
    r.polygons.push_back(MapPolygon{{{q.p[0], q.p[1], q.p[2], q.p[3]}}});
    return r;
}

constexpr std::string_view kAttribution =
    "Tessera sample geometry: an invented archipelago, original data, MIT";

} // namespace

const MapPlace* MapPack::place(std::string_view key) const noexcept {
    for (const MapPlace& p : places) {
        if (p.key == key) {
            return &p;
        }
    }
    return nullptr;
}

MapLonLat map_region_center(const MapRegion& region) noexcept {
    const std::vector<MapLonLat>* best = nullptr;
    double best_area = -1.0;
    for (const MapPolygon& polygon : region.polygons) {
        if (polygon.rings.empty() || polygon.rings[0].empty()) {
            continue;
        }
        double lo_x = 1e9, hi_x = -1e9, lo_y = 1e9, hi_y = -1e9;
        for (const MapLonLat& p : polygon.rings[0]) {
            lo_x = std::min(lo_x, p.lon);
            hi_x = std::max(hi_x, p.lon);
            lo_y = std::min(lo_y, p.lat);
            hi_y = std::max(hi_y, p.lat);
        }
        const double area = (hi_x - lo_x) * (hi_y - lo_y);
        if (area > best_area) {
            best_area = area;
            best = &polygon.rings[0];
        }
    }
    if (best == nullptr) {
        return {};
    }
    double lo_x = 1e9, hi_x = -1e9, lo_y = 1e9, hi_y = -1e9;
    for (const MapLonLat& p : *best) {
        lo_x = std::min(lo_x, p.lon);
        hi_x = std::max(hi_x, p.lon);
        lo_y = std::min(lo_y, p.lat);
        hi_y = std::max(hi_y, p.lat);
    }
    return {(lo_x + hi_x) * 0.5, (lo_y + hi_y) * 0.5};
}

std::shared_ptr<const MapPack> map_sample_pack() {
    static const std::shared_ptr<const MapPack> pack = [] {
        auto out = std::make_shared<MapPack>();
        // A 4 x 4 lattice of vertices, jittered so the coast is not a grid; regions are the cells,
        // so neighbours share their edges exactly.
        const double lon[4] = {-30.0, -10.0, 10.0, 30.0};
        const double lat[4] = {20.0, 8.0, -2.0, -14.0};
        const double jx[4][4] = {
            {0, 1.5, -1.0, 0}, {-1.0, 2.0, 1.0, -1.5}, {1.0, -2.0, 1.5, 1.0}, {0, -1.0, 2.0, 0}};
        const double jy[4][4] = {
            {0, -1.5, 1.0, 0}, {1.5, 1.0, -1.5, 1.0}, {-1.0, 1.5, 1.0, -1.0}, {0, 1.0, -1.0, 0}};
        const auto vertex = [&](int row, int col) {
            return MapLonLat{lon[col] + jx[row][col], lat[row] + jy[row][col]};
        };
        const char* keys[9] = {"ALD", "BRN", "COR", "DUN", "EMB", "FAL", "GLE", "HAR", "IVY"};
        const char* names[9] = {"Aldmoor", "Brennick",   "Corvane",    "Dunwick", "Embervale",
                                "Falmere", "Glenhollow", "Harrowgate", "Ivywick"};
        MapGeometry isles;
        isles.id = "isles";
        isles.attribution = std::string(kAttribution);
        std::array<Quad, 9> quads{};
        for (int i = 0; i < 9; ++i) {
            const int r = i / 3;
            const int c = i % 3;
            quads[static_cast<std::size_t>(i)] = {
                {vertex(r, c), vertex(r, c + 1), vertex(r + 1, c + 1), vertex(r + 1, c)}};
            MapRegion region = quad_region(keys[i], names[i], quads[static_cast<std::size_t>(i)]);
            if (i == 0) {
                region.child_geometry = "isles-ald";
            }
            if (i == 2) { // an offshore island
                region.polygons.push_back(
                    MapPolygon{{{{26.0, 21.5}, {29.0, 21.5}, {29.0, 23.5}, {26.0, 23.5}}}});
            }
            if (i == 4) { // a lake
                const Quad& q = quads[4];
                region.polygons[0].rings.push_back(
                    {bilinear(q, 0.12, 0.62), bilinear(q, 0.38, 0.62), bilinear(q, 0.38, 0.88),
                     bilinear(q, 0.12, 0.88)});
            }
            isles.regions.push_back(std::move(region));
        }
        MapGeometry ald;
        ald.id = "isles-ald";
        ald.attribution = std::string(kAttribution);
        const char* sub_names[4] = {"Aldmoor North-West", "Aldmoor North-East",
                                    "Aldmoor South-West", "Aldmoor South-East"};
        for (int i = 0; i < 4; ++i) {
            const double u0 = (i % 2) * 0.5;
            const double v0 = (i / 2) * 0.5;
            const Quad sub{{bilinear(quads[0], u0, v0), bilinear(quads[0], u0 + 0.5, v0),
                            bilinear(quads[0], u0 + 0.5, v0 + 0.5),
                            bilinear(quads[0], u0, v0 + 0.5)}};
            ald.regions.push_back(quad_region("ALD-" + std::to_string(i + 1), sub_names[i], sub));
        }
        std::vector<MatrixDiagnostic> diagnostics;
        (void)out->geometries.register_geometry(std::move(isles), &diagnostics);
        (void)out->geometries.register_geometry(std::move(ald), &diagnostics);
        for (const bool hex : {true, false}) {
            MapTileLayout layout;
            layout.id = hex ? "isles-hex" : "isles-pixel";
            layout.shape = hex ? MapCellShape::Hex : MapCellShape::Square;
            for (int i = 0; i < 9; ++i) {
                layout.cells.push_back({keys[i], i % 3, i / 3});
            }
            (void)out->layouts.register_layout(std::move(layout), &diagnostics);
        }
        out->places = {{"port-ald", "Aldmoor Quay", {-21.0, 14.0}},
                       {"port-brn", "Brennick Pier", {0.0, 15.0}},
                       {"port-cor", "Corvane Dock", {19.0, 14.0}},
                       {"port-emb", "Embervale Cove", {0.0, 3.0}},
                       {"port-gle", "Glenhollow Wharf", {-20.0, -8.0}},
                       {"port-ivy", "Ivywick Harbour", {20.0, -7.0}}};
        return std::shared_ptr<const MapPack>(std::move(out));
    }();
    return pack;
}

} // namespace tessera::ui::chart
