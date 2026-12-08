// SPDX-License-Identifier: MIT
//
// MapViewport: conversions, anchored zoom, pan, clamping, fitting and the visible tile set.

#include "tessera/ui/map/map_viewport.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {
int g_failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}
bool near(double a, double b, double tol = 1e-6) {
    return std::fabs(a - b) <= tol;
}

using namespace tessera::ui::map;

MapViewport view(double zoom, LatLng c = {0, 0}, double w = 512, double h = 512) {
    MapViewport v;
    v.center = c;
    v.zoom = zoom;
    v.width = w;
    v.height = h;
    v.clamp();
    return v;
}

void conversions() {
    const MapViewport v = view(5.0, {48.85, 2.35});
    const ScreenPoint mid = v.to_screen(v.center);
    expect(near(mid.x, 256.0, 1e-6) && near(mid.y, 256.0, 1e-6),
           "the centre is the middle of the view");
    const LatLng back = v.to_lat_lng({100.0, 400.0});
    const ScreenPoint again = v.to_screen(back);
    expect(near(again.x, 100.0, 1e-6) && near(again.y, 400.0, 1e-6), "screen/geo round trip");
    const MapViewport e = view(3.0, {0.0, 179.0});
    expect(e.to_screen({0.0, -179.0}).x > 256.0 && e.to_screen({0.0, -179.0}).x < 300.0,
           "a point across the antimeridian is drawn on the near side");
}

void anchored_zoom() {
    MapViewport v = view(6.0, {40.0, -3.0});
    const ScreenPoint anchor{400.0, 120.0};
    const LatLng under = v.to_lat_lng(anchor);
    v.zoom_about(8.3, anchor);
    expect(near(v.zoom, 8.3), "fractional zoom is kept");
    const ScreenPoint now = v.to_screen(under);
    expect(near(now.x, anchor.x, 1e-3) && near(now.y, anchor.y, 1e-3),
           "the point under the anchor stays under it");
    v.zoom_about(99.0, anchor);
    expect(near(v.zoom, v.max_zoom), "zoom clamps to the maximum");
    v.zoom_about(-4.0, anchor);
    expect(v.zoom >= std::log2(512.0 / 256.0) - 1e-9,
           "zoom never lets the world shrink below the view");
}

void pan_and_clamp() {
    MapViewport v = view(4.0, {0.0, 0.0});
    const ScreenPoint before = v.to_screen({10.0, 20.0});
    v.pan_by(30.0, -12.0);
    const ScreenPoint after = v.to_screen({10.0, 20.0});
    expect(near(after.x - before.x, 30.0, 1e-6) && near(after.y - before.y, -12.0, 1e-6),
           "a drag moves the content by the drag");
    v.pan_by(0.0, 1.0e7);
    expect(v.center.lat < 85.06, "the latitude stays in range");
    const double top = v.to_screen({kMaxMercatorLatitude, v.center.lng}).y;
    expect(near(top, 0.0, 1e-3), "panning north stops with the pole at the top edge");
    v.pan_by(1.0e6, 0.0);
    expect(v.center.lng >= -180.0 && v.center.lng < 180.0, "longitude wraps");
    MapViewport bad = view(3.0);
    bad.center = {NAN, INFINITY};
    bad.zoom = NAN;
    bad.clamp();
    expect(std::isfinite(bad.zoom) && bad.center.lat == 0.0 && bad.center.lng == 0.0,
           "non-finite state is repaired");
}

void fit() {
    MapViewport v = view(2.0);
    v.fit_bounds({40.0, -5.0}, {50.0, 10.0}, 20.0);
    const ScreenPoint sw = v.to_screen({40.0, -5.0});
    const ScreenPoint ne = v.to_screen({50.0, 10.0});
    expect(sw.x >= 19.0 && sw.y <= 493.0 && ne.x <= 493.0 && ne.y >= 19.0,
           "the box fits with padding");
}

void tiles() {
    const MapViewport v = view(3.0, {0.0, 0.0});
    std::vector<VisibleTile> t;
    v.visible_tiles(3, t);
    expect(t.size() == 4, "512 px at zoom 3 centred on a tile corner covers 2x2 tiles");
    bool ok = true;
    for (const VisibleTile& a : t) {
        ok = ok && a.x1 - a.x0 == 256 && a.y1 - a.y0 == 256;
    }
    expect(ok, "tiles are 256 px at an integer zoom");
    MapViewport f = view(3.4, {20.0, 30.0}, 700, 500);
    t.clear();
    f.visible_tiles(f.tile_zoom(0, 18), t);
    bool seams = true;
    for (const VisibleTile& a : t) {
        for (const VisibleTile& b : t) {
            if (a.row == b.row && b.column == a.column + 1) {
                seams = seams && a.x1 == b.x0;
            }
            if (a.column == b.column && b.row == a.row + 1) {
                seams = seams && a.y1 == b.y0;
            }
        }
    }
    expect(seams && !t.empty(),
           "neighbouring tiles share exact edges (no seams) at fractional zoom");
    expect(f.tile_zoom(0, 18) == 3 && view(3.6).tile_zoom(0, 18) == 4, "tile level is round(zoom)");
    expect(view(9.0).tile_zoom(0, 5) == 5, "tile level clamps to the source range");
    const MapViewport w = view(2.0, {0.0, 179.0}, 800, 256);
    t.clear();
    w.visible_tiles(2, t);
    bool wrapped = false;
    for (const VisibleTile& a : t) {
        wrapped = wrapped || (a.column >= 4 && a.id.x == a.column - 4);
    }
    expect(wrapped, "columns past the antimeridian wrap to real tile ids");
    expect(w.height == 256.0, "viewport kept its height");
    t.clear();
    view(5.0, {0, 0}, 4000, 4000).visible_tiles(5, t, 10);
    expect(t.size() == 10, "the tile count is capped");
    t.clear();
    view(5.0, {0, 0}, 4000, 4000).visible_tiles(5, t, 512);
    bool nearest_first = true;
    for (std::size_t i = 1; i < t.size(); ++i) {
        const double a = std::hypot((t[i - 1].x0 + t[i - 1].x1) / 2.0 - 2000.0,
                                    (t[i - 1].y0 + t[i - 1].y1) / 2.0 - 2000.0);
        const double b =
            std::hypot((t[i].x0 + t[i].x1) / 2.0 - 2000.0, (t[i].y0 + t[i].y1) / 2.0 - 2000.0);
        nearest_first = nearest_first && a <= b + 1e-9;
    }
    expect(nearest_first, "tiles are ordered nearest the centre first");
}

} // namespace

int main() {
    conversions();
    anchored_zoom();
    pan_and_clamp();
    fit();
    tiles();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("map_viewport: ok");
    return 0;
}
