// SPDX-License-Identifier: MIT
// Great-circle arcs, routes, antimeridian cutting, hidden-point splitting and flow beads
// (docs/design/chart-map-family.md section 5).

#include "chart_map_support.hpp"
#include "tessera/ui/chart/chart_map_arc.hpp"

#include <limits>
#include <vector>

namespace {

using namespace tessera::ui::chart;
using tessera::rendering::path::PointF;
using tessera::test::chart_map::expect;
using tessera::test::chart_map::finish;
using tessera::test::chart_map::near;

void geodesic() {
    const MapPolylineSet eq = map_arc({0, 0}, {90, 0});
    expect(eq.size() == 1 && eq[0].size() == 46, "equator arc: 45 two-degree segments");
    expect(eq[0].front() == MapLonLat{0, 0} && eq[0].back() == MapLonLat{90, 0},
           "endpoints are kept");
    bool flat = true;
    for (const MapLonLat& p : eq[0]) {
        flat = flat && near(p.lat, 0.0, 1e-9);
    }
    expect(flat, "an equatorial great circle stays on the equator");

    MapArcOptions fine;
    fine.max_step_deg = 1.0;
    const MapPolylineSet bow = map_arc({0, 60}, {90, 60}, fine);
    expect(bow.size() == 1 && bow[0].size() == 43, "42 one-degree segments");
    expect(near(bow[0][21].lat, 67.79, 0.01) && near(bow[0][21].lon, 45.0, 0.01),
           "a great circle bows towards the pole");

    MapArcOptions straight = fine;
    straight.straight = true;
    const MapPolylineSet flat_line = map_arc({0, 60}, {90, 60}, straight);
    expect(!flat_line.empty() && near(flat_line[0][flat_line[0].size() / 2].lat, 60.0, 1e-9),
           "the straight option keeps a constant latitude");

    expect(near(map_angular_distance_deg({0, 0}, {0, 90}), 90.0, 1e-9), "pole is 90 degrees away");
    expect(near(map_angular_distance_deg({10, 20}, {10, 20}), 0.0, 1e-9), "same point is 0 away");
    const MapPolylineSet same = map_arc({5, 5}, {5, 5});
    expect(same.size() == 1 && same[0].size() == 2, "a zero-length arc still has both endpoints");
    expect(map_arc({std::numeric_limits<double>::quiet_NaN(), 0}, {1, 1}).empty(),
           "NaN gives no arc");
    const MapPolylineSet antipodal = map_arc({0, 0}, {180, 0});
    expect(!antipodal.empty(), "an antipodal arc degrades to a straight one instead of failing");
}

void antimeridian() {
    const MapPolylineSet cut = map_arc({170, 0}, {-170, 0});
    expect(cut.size() == 2, "the arc across the antimeridian splits in two");
    if (cut.size() == 2) {
        expect(cut[0].front() == MapLonLat{170, 0} && cut[1].back() == MapLonLat{-170, 0},
               "outer endpoints are kept");
        expect(near(cut[0].back().lon, 180.0) && near(cut[1].front().lon, -180.0),
               "pieces end on the meridian");
        expect(near(cut[0].back().lat, 0.0, 1e-6) && near(cut[1].front().lat, 0.0, 1e-6),
               "same latitude at the cut");
        bool ok = true;
        for (const MapLonLat& p : cut[0]) {
            ok = ok && p.lon >= 170.0;
        }
        for (const MapLonLat& p : cut[1]) {
            ok = ok && p.lon <= -170.0;
        }
        expect(ok, "each piece stays on its own side");
    }
    MapArcOptions straight;
    straight.straight = true;
    const MapPolylineSet tilt = map_arc({170, 0}, {-170, 20}, straight);
    expect(tilt.size() == 2 && near(tilt[0].back().lat, 10.0, 1e-6),
           "the crossing latitude is interpolated");
    const MapPolylineSet none = map_arc({-30, 0}, {30, 0});
    expect(none.size() == 1, "an arc through the prime meridian is not cut");
}

void routes() {
    const std::vector<MapLonLat> three{{0, 0}, {10, 0}, {20, 0}};
    const MapPolylineSet r = map_route(three);
    expect(r.size() == 1 && r[0].size() == 11, "two legs share their vertex: 5 + 5 segments");
    expect(map_route(std::vector<MapLonLat>{{0, 0}}).empty(), "one vertex is no route");
    const std::vector<MapLonLat> across{{160, 0}, {-170, 0}, {-160, 0}};
    expect(map_route(across).size() == 2, "a route is cut once at the antimeridian");
}

void projected() {
    MapProjectionSpec s;
    s.kind = MapProjectionKind::Orthographic;
    const MapTransform t{100.0, 0.0, 0.0};
    const auto runs = map_project_polylines(s, t, map_arc({0, 0}, {120, 0}));
    expect(runs.size() == 1 && !runs[0].empty(), "the hidden tail of an arc is dropped");
    if (!runs.empty() && !runs[0].empty()) {
        expect(runs[0].back().x > 99.0f && runs[0].back().x < 100.001f,
               "the visible run ends at the limb");
    }
    const auto all = map_project_polylines(s, t, map_arc({170, 0}, {-170, 0}));
    expect(all.empty(), "an arc entirely on the far side leaves nothing");
}

void polylines_and_beads() {
    const std::vector<PointF> line{{0, 0}, {10, 0}, {10, 10}};
    expect(near(map_polyline_length(line), 20.0), "polyline length");
    const PointF mid = map_polyline_point_at(line, 15.0);
    expect(near(mid.x, 10.0) && near(mid.y, 5.0), "point along the second segment");
    const PointF end = map_polyline_point_at(line, 100.0);
    expect(near(end.x, 10.0) && near(end.y, 10.0), "distance clamps to the end");
    expect(map_polyline_point_at({}, 3.0).x == 0.0f, "an empty line gives the origin");

    const std::vector<PointF> bar{{0, 0}, {40, 0}};
    const auto rest = map_flow_beads(bar, 4, 0.0, false);
    expect(rest.size() == 4 && near(rest[0].x, 5.0) && near(rest[3].x, 35.0),
           "rest positions are slot centres");
    const auto moved = map_flow_beads(bar, 4, 0.5, false);
    expect(moved.size() == 4 && near(moved[0].x, 10.0) && near(moved[3].x, 0.0),
           "phase shifts and wraps");
    const auto still = map_flow_beads(bar, 4, 0.5, true);
    expect(still.size() == 4 && near(still[0].x, 5.0), "reduced motion ignores the phase");
    const auto wrapped = map_flow_beads(bar, 4, 1.5, false);
    expect(near(wrapped[0].x, moved[0].x), "phase wraps modulo 1");
    expect(map_flow_beads(bar, 0, 0.0, false).empty(), "zero beads");
    expect(map_flow_beads({}, 3, 0.0, false).empty(), "no line, no beads");
}

} // namespace

int main() {
    geodesic();
    antimeridian();
    routes();
    projected();
    polylines_and_beads();
    return finish("chart_map_arc");
}
