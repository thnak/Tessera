// SPDX-License-Identifier: MIT
//
// Web-Mercator tile math and the tile source seam (docs/design/map-component.md sections 2 and 3).

#include "tessera/ui/map/tile_math.hpp"
#include "tessera/ui/map/tile_source.hpp"

#include <cmath>
#include <cstdio>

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

void projection_anchors() {
    const WorldPoint origin = project({0.0, 0.0}, 0.0, 256);
    expect(near(origin.x, 128.0) && near(origin.y, 128.0), "(0,0) is the middle of the z0 world");
    const WorldPoint z1 = project({0.0, 0.0}, 1.0, 256);
    expect(near(z1.x, 256.0) && near(z1.y, 256.0), "zoom doubles the world");
    const WorldPoint frac = project({0.0, 0.0}, 0.5, 256);
    expect(near(frac.x, 128.0 * std::sqrt(2.0)), "fractional zoom scales by 2^zoom");
    const WorldPoint west = project({0.0, -180.0}, 3.0, 256);
    expect(near(west.x, 0.0), "-180 is the left edge");
    const WorldPoint north = project({kMaxMercatorLatitude, 0.0}, 2.0, 256);
    expect(near(north.y, 0.0, 1e-6), "the Mercator limit is the top edge");
    const WorldPoint clamped = project({90.0, 0.0}, 2.0, 256);
    expect(near(clamped.y, north.y), "latitude beyond the limit clamps");
}

void round_trip() {
    for (const LatLng p : {LatLng{51.5074, -0.1278}, LatLng{-33.8688, 151.2093}, LatLng{0.0, 0.0},
                           LatLng{84.0, 179.5}}) {
        for (const double zoom : {0.0, 3.7, 12.25, 18.0}) {
            const LatLng q = unproject(project(p, zoom, 256), zoom, 256);
            expect(near(q.lat, p.lat, 1e-6) && near(q.lng, p.lng, 1e-6),
                   "project/unproject round trip");
        }
    }
}

void tile_indices() {
    // London at zoom 10 is the well known tile 10/511/340.
    const WorldPoint w = project({51.5074, -0.1278}, 10.0, 256);
    expect(static_cast<int>(w.x / 256) == 511 && static_cast<int>(w.y / 256) == 340,
           "London lands in tile 10/511/340");
    expect(wrap_tile_x(-1, 3) == 7 && wrap_tile_x(8, 3) == 0 && wrap_tile_x(17, 3) == 1,
           "columns wrap around the antimeridian");
    expect(tile_row_valid(0, 3) && tile_row_valid(7, 3) && !tile_row_valid(-1, 3) &&
               !tile_row_valid(8, 3),
           "rows do not wrap");
    expect(parent_tile({5, 17, 9}) == TileId{4, 8, 4} && parent_tile({0, 0, 0}) == TileId{0, 0, 0},
           "parent tile");
    expect(tile_key({3, 1, 2}) != tile_key({3, 2, 1}) &&
               tile_key({3, 1, 2}) != tile_key({4, 1, 2}) &&
               tile_key({3, 1, 2}) == tile_key({3, 1, 2}),
           "tile keys are distinct and stable");
}

void normalisation() {
    expect(near(wrap_longitude(190.0), -170.0) && near(wrap_longitude(-190.0), 170.0) &&
               near(wrap_longitude(180.0), -180.0) && near(wrap_longitude(0.0), 0.0),
           "longitude wraps to [-180, 180)");
    expect(clamp_latitude(NAN) == 0.0 && wrap_longitude(INFINITY) == 0.0,
           "non-finite input is safe");
}

void source_seam() {
    TileSource s;
    s.url_template = "https://{s}.example.test/{z}/{x}/{y}.png";
    s.subdomains = {"a", "b", "c"};
    s.attribution = "Example credit";
    expect(s.validate().empty(), "a complete source validates");
    expect(s.expand({4, 5, 6}) == "https://c.example.test/4/5/6.png",
           "placeholders expand, subdomain by (x+y)");
    expect(s.expand({4, 5, 6}) == s.expand({4, 5, 6}), "the same tile always asks the same host");
    TileSource bad = s;
    bad.attribution.clear();
    expect(!bad.validate().empty(), "attribution is required");
    bad = s;
    bad.url_template = "https://example.test/{z}/{x}.png";
    expect(!bad.validate().empty(), "a template without {y} is refused");
    bad = s;
    bad.subdomains.clear();
    expect(!bad.validate().empty(), "{s} needs subdomains");
    bad = s;
    bad.min_zoom = 5;
    bad.max_zoom = 2;
    expect(!bad.validate().empty(), "an inverted zoom range is refused");
    TilePixels px;
    px.size = 2;
    px.rgba.assign(16, 0);
    expect(px.valid_for(2) && !px.valid_for(4), "pixel buffers are checked against the tile size");
}

} // namespace

int main() {
    projection_anchors();
    round_trip();
    tile_indices();
    normalisation();
    source_seam();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("map_tile_math: ok");
    return 0;
}
