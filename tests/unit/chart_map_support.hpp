// SPDX-License-Identifier: MIT
//
// Shared fixtures of the map chart tests (chart_map_*): a failure counter and small square
// geometries. Deterministic, no clock.

#pragma once

#include "tessera/ui/chart/chart_map_geo.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace tessera::test::chart_map {

inline int g_failures = 0;

inline void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

inline bool near(double a, double b, double tol = 1e-3) {
    return std::fabs(a - b) <= tol;
}

inline int finish(const char* name) {
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("%s: ok\n", name);
    return 0;
}

// An axis-aligned lon/lat box as one polygon (counter-clockwise on a lon-right, lat-up map).
inline tessera::ui::chart::MapPolygon box(double lon0, double lat0, double lon1, double lat1) {
    return {{{{lon0, lat0}, {lon1, lat0}, {lon1, lat1}, {lon0, lat1}}}};
}

inline tessera::ui::chart::MapRegion region(std::string key, std::string name,
                                            tessera::ui::chart::MapPolygon polygon,
                                            std::string child = {}) {
    tessera::ui::chart::MapRegion r;
    r.key = std::move(key);
    r.name = std::move(name);
    r.polygons.push_back(std::move(polygon));
    r.child_geometry = std::move(child);
    return r;
}

// Three regions on a 20 x 20 degree extent: A (0..10, 0..10), B (10..20, 0..10) with a hole at
// lon 13..17 lat 3..7, and C (0..10, 10..20).
inline tessera::ui::chart::MapGeometry grid_geometry() {
    using namespace tessera::ui::chart;
    MapGeometry g;
    g.id = "grid";
    g.attribution = "test fixture";
    g.regions.push_back(region("A", "Alpha", box(0, 0, 10, 10)));
    MapPolygon with_hole = box(10, 0, 20, 10);
    with_hole.rings.push_back({{13, 3}, {17, 3}, {17, 7}, {13, 7}});
    g.regions.push_back(region("B", "Beta", with_hole));
    g.regions.push_back(region("C", "Gamma", box(0, 10, 10, 20)));
    return g;
}

} // namespace tessera::test::chart_map
