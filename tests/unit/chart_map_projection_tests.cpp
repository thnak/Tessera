// SPDX-License-Identifier: MIT
// Map projections and the fit transform (docs/design/chart-map-family.md section 2).

#include "chart_map_support.hpp"
#include "tessera/ui/chart/chart_map_projection.hpp"

#include <limits>
#include <vector>

namespace {

using namespace tessera::ui::chart;
using tessera::test::chart_map::expect;
using tessera::test::chart_map::finish;
using tessera::test::chart_map::near;

constexpr double kPi = 3.14159265358979323846;

void wrap_and_invalid() {
    expect(near(map_wrap_longitude(190.0), -170.0), "190 wraps to -170");
    expect(near(map_wrap_longitude(180.0), -180.0), "180 wraps to -180");
    expect(near(map_wrap_longitude(-190.0), 170.0), "-190 wraps to 170");
    expect(map_wrap_longitude(std::numeric_limits<double>::quiet_NaN()) == 0.0, "NaN wraps to 0");
    const MapProjectionSpec merc;
    expect(!map_project(merc, {std::numeric_limits<double>::quiet_NaN(), 0.0}),
           "NaN lon does not project");
    const std::optional<MapXY> pole = map_project(merc, {0.0, 89.9});
    expect(pole && std::isfinite(pole->y), "Mercator clamps the latitude so the pole stays finite");
}

void cylindrical() {
    MapProjectionSpec s;
    s.kind = MapProjectionKind::Mercator;
    const auto origin = map_project(s, {0, 0});
    expect(origin && near(origin->x, 0.0) && near(origin->y, 0.0), "Mercator origin");
    const auto east = map_project(s, {90, 0});
    expect(east && near(east->x, kPi / 2.0), "Mercator x is longitude in radians");
    const auto north = map_project(s, {0, 45});
    expect(north && near(north->y, -0.881374, 1e-5), "Mercator y of 45 degrees, down is positive");
    s.kind = MapProjectionKind::EqualArea;
    const auto ea = map_project(s, {0, 30});
    expect(ea && near(ea->y, -0.5), "equal-area y is sin(lat)");
    s.kind = MapProjectionKind::Equirectangular;
    const auto eq = map_project(s, {0, 30});
    expect(eq && near(eq->y, -kPi / 6.0), "equirectangular y is the latitude in radians");
    s.center_lon = 100.0;
    const auto centred = map_project(s, {100, 0});
    expect(centred && near(centred->x, 0.0), "the central meridian maps to x = 0");
}

void orthographic() {
    MapProjectionSpec s;
    s.kind = MapProjectionKind::Orthographic;
    expect(map_project(s, {0, 0}).has_value(), "the globe centre is visible");
    expect(!map_project(s, {180, 0}).has_value(), "the far side is hidden");
    const auto p = map_project(s, {60, 0});
    expect(p && near(p->x, 0.866025, 1e-5) && near(p->y, 0.0),
           "orthographic x is cos(lat) sin(dlon)");
    s.center_lon = 90.0;
    const auto rotated = map_project(s, {90, 0});
    expect(rotated && near(rotated->x, 0.0) && near(rotated->y, 0.0),
           "rotating the globe moves the centre");
    expect(!map_project(s, {-90, 0}).has_value(), "rotation hides the opposite side");
    s.center_lat = 90.0;
    const auto top = map_project(s, {0, 90});
    expect(top && near(top->x, 0.0) && near(top->y, 0.0), "tilting to the pole centres the pole");
    expect(!map_unproject(s, {1.2, 0.0}).has_value(), "outside the disc has no inverse");
}

void round_trips() {
    const std::vector<MapLonLat> samples{{0, 0}, {-96, 38}, {30.5, -20.25}, {120, 60}, {-60, -45}};
    for (const MapProjectionKind kind :
         {MapProjectionKind::Mercator, MapProjectionKind::Equirectangular,
          MapProjectionKind::EqualArea, MapProjectionKind::Albers,
          MapProjectionKind::Orthographic}) {
        MapProjectionSpec s;
        s.kind = kind;
        s.center_lon = kind == MapProjectionKind::Orthographic ? 100.0 : -96.0;
        s.center_lat = kind == MapProjectionKind::Orthographic ? 40.0 : 37.5;
        for (const MapLonLat& p : samples) {
            const auto xy = map_project(s, p);
            if (!xy) {
                continue; // hidden on the globe, or beyond an Albers cone
            }
            const auto back = map_unproject(s, *xy);
            const bool ok = back && near(back->lat, p.lat, 1e-6) &&
                            near(map_wrap_longitude(back->lon - p.lon), 0.0, 1e-6);
            expect(ok, "projection round-trips inside its domain");
        }
    }
}

void fit() {
    MapProjectionSpec s;
    s.kind = MapProjectionKind::Equirectangular;
    const std::vector<MapLonLat> pts{{-10, -10}, {10, 10}};
    const MapTransform t = map_fit(s, pts, {0, 0, 200, 100}, 0.0f);
    const auto c = t.apply(*map_project(s, {0, 0}));
    expect(near(c.x, 100.0) && near(c.y, 50.0), "the extent is centred in the area");
    const auto lo = t.apply(*map_project(s, {-10, -10}));
    const auto hi = t.apply(*map_project(s, {10, 10}));
    expect(near(std::fabs(hi.y - lo.y), 100.0, 0.01), "the taller side fills the area");
    const MapTransform empty = map_fit(s, {}, {10, 20, 100, 60}, 0.0f);
    const auto mid = empty.apply({0.0, 0.0});
    expect(near(mid.x, 60.0) && near(mid.y, 50.0), "no points: centred identity");
    const MapTransform padded = map_fit(s, pts, {0, 0, 200, 100}, 10.0f);
    const auto plo = padded.apply(*map_project(s, {-10, 10}));
    expect(near(plo.y, 10.0, 0.01), "padding insets the fitted extent");
}

} // namespace

int main() {
    wrap_and_invalid();
    cylindrical();
    orthographic();
    round_trips();
    fit();
    return finish("chart_map_projection");
}
