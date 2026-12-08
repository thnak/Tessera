// SPDX-License-Identifier: MIT
// Choropleth and bubble layout, hit testing with holes, keyboard order, the data table and the
// hidden side of a globe (docs/design/chart-map-family.md section 4).

#include "chart_map_support.hpp"
#include "tessera/ui/chart/chart_map_choropleth.hpp"

#include <limits>
#include <vector>

namespace {

using namespace tessera::ui::chart;
using tessera::rendering::path::PointF;
using tessera::rendering::path::Rgba8;
using tessera::rendering::rhi::Rect;
using tessera::test::chart_map::box;
using tessera::test::chart_map::expect;
using tessera::test::chart_map::finish;
using tessera::test::chart_map::grid_geometry;
using tessera::test::chart_map::near;
using tessera::test::chart_map::region;

ChoroplethOptions flat_options() {
    ChoroplethOptions o;
    o.projection.kind = MapProjectionKind::Equirectangular;
    o.padding = 0.0f;
    return o;
}

// 20 x 20 degrees on a 400 x 400 area: one degree is 20 pixels, lat 20 at y = 0.
const Rect kArea{0, 0, 400, 400};

void fills_and_geometry() {
    const MapGeometry g = grid_geometry();
    const ChoroplethOptions o = flat_options();
    const ChoroplethLayout l = layout_choropleth(g, {{"A", 10.0}, {"B", 30.0}}, o, kArea);
    expect(l.regions.size() == 3 && near(l.min, 10.0) && near(l.max, 30.0),
           "one entry per region, data extent");
    expect(l.regions[0].has_value && near(l.regions[0].t, 0.0) && l.regions[1].has_value &&
               near(l.regions[1].t, 1.0),
           "values map onto the scale");
    const Rgba8 low = o.scale.low;
    const Rgba8 high = o.scale.high;
    expect(l.regions[0].color.r == low.r && l.regions[0].color.b == low.b,
           "the lowest value is the low colour");
    expect(l.regions[1].color.r == high.r && l.regions[1].color.b == high.b,
           "the highest value is the high colour");
    expect(!l.regions[2].has_value && l.regions[2].color.a == o.scale.no_data.a &&
               l.regions[2].color.r == o.scale.no_data.r,
           "a region without data takes the no-data colour");
    expect(near(l.regions[0].centroid.x, 100.0, 0.5) && near(l.regions[0].centroid.y, 300.0, 0.5),
           "centroid of A");
    expect(near(l.regions[0].bounds.x, 0.0, 0.5) && near(l.regions[0].bounds.width, 200.0, 0.5) &&
               near(l.regions[0].bounds.y, 200.0, 0.5) &&
               near(l.regions[0].bounds.height, 200.0, 0.5),
           "bounds of A");
    expect(l.diagnostics.empty(), "a clean join has no diagnostics");

    ChoroplethOptions forced = o;
    forced.scale.min = 0.0;
    forced.scale.max = 100.0;
    const ChoroplethLayout lf = layout_choropleth(g, {{"A", 10.0}, {"B", 30.0}}, forced, kArea);
    expect(near(lf.regions[1].t, 0.3), "a forced extent overrides the data extent");

    ChoroplethOptions ranged = o;
    ranged.scale.use_ranges = true;
    ranged.scale.ranges.push_back({0.0, 15.0, {200, 0, 0, 255}, "low"});
    const ChoroplethLayout lr = layout_choropleth(g, {{"A", 10.0}, {"B", 30.0}}, ranged, kArea);
    expect(lr.regions[0].range == 0 && lr.regions[0].color.r == 200 &&
               lr.regions[1].range == kMatrixNone,
           "range scales pick the matching band; outside every band is no data");

    const ChoroplethLayout lj = layout_choropleth(g, {{"Q", 1.0}}, o, kArea);
    expect(lj.diagnostics.size() == 1 && lj.diagnostics[0].code == kMapJoinUnmatched &&
               near(lj.min, 0.0) && near(lj.max, 1.0),
           "join diagnostics surface; with no data the extent is 0..1");
}

void hit_testing() {
    const MapGeometry g = grid_geometry();
    const ChoroplethLayout l = layout_choropleth(g, {{"A", 1.0}}, flat_options(), kArea);
    expect(choropleth_region_at(l, {100, 300}) == 0, "hit A");
    expect(choropleth_region_at(l, {230, 300}) == 1, "hit B outside its hole");
    expect(choropleth_region_at(l, {300, 300}) == kMatrixNone, "a hole is not hit");
    expect(choropleth_region_at(l, {100, 100}) == 2, "hit C");
    expect(choropleth_region_at(l, {390, 20}) == kMatrixNone, "empty space");
}

void keyboard() {
    const MapGeometry g = grid_geometry();
    const ChoroplethLayout l = layout_choropleth(g, {}, flat_options(), kArea);
    expect(choropleth_navigate(l, kMatrixNone, MapNavDirection::Next) == 2,
           "start at the first region in reading order (C)");
    expect(choropleth_navigate(l, 0, MapNavDirection::Right) == 1, "right from A is B");
    expect(choropleth_navigate(l, 0, MapNavDirection::Up) == 2, "up from A is C");
    expect(choropleth_navigate(l, 1, MapNavDirection::Left) == 0, "left from B is A");
    expect(choropleth_navigate(l, 2, MapNavDirection::Down) == 0,
           "down from C prefers the straight line (A)");
    expect(choropleth_navigate(l, 1, MapNavDirection::Right) == 1, "nothing to the right: stay");
    expect(choropleth_navigate(l, 2, MapNavDirection::Next) == 0 &&
               choropleth_navigate(l, 0, MapNavDirection::Next) == 1,
           "Next walks reading order");
    expect(choropleth_navigate(l, 1, MapNavDirection::Previous) == 0 &&
               choropleth_navigate(l, 2, MapNavDirection::Previous) == 2,
           "Previous walks back and stops at the first");
}

void bubbles_and_table() {
    const MapGeometry g = grid_geometry();
    const ChoroplethLayout l =
        layout_choropleth(g, {{"A", 10.0}, {"B", 30.0}}, flat_options(), kArea);
    const std::vector<MapBubble> b = layout_map_bubbles(l);
    expect(b.size() == 2 && b[0].region == 1 && near(b[0].radius, 24.0) &&
               near(b[1].radius, 24.0 * 0.57735, 0.01),
           "area-proportional radii, largest first");
    expect(near(b[0].center.x, 300.0, 0.5), "bubbles sit on the region centroid");
    const ChoroplethLayout tiny =
        layout_choropleth(g, {{"A", 1.0}, {"B", 10000.0}}, flat_options(), kArea);
    const std::vector<MapBubble> t = layout_map_bubbles(tiny);
    expect(t.size() == 2 && near(t[1].radius, 2.0), "the radius floor keeps small values visible");
    const ChoroplethLayout neg =
        layout_choropleth(g, {{"A", -4.0}, {"B", 0.0}}, flat_options(), kArea);
    expect(layout_map_bubbles(neg).empty(), "non-positive values draw no bubble");

    const std::vector<MapTableRow> rows = choropleth_table(g, l);
    expect(rows.size() == 3 && rows[0].name == "Alpha" && rows[0].value == "10" &&
               rows[1].name == "Beta" && rows[1].value == "30" && rows[2].name == "Gamma" &&
               rows[2].value.empty() && rows[2].key == "C",
           "the data-table fallback is sorted by name with locale-free values");
}

void globe() {
    MapGeometry g;
    g.id = "globe";
    g.attribution = "test";
    g.regions.push_back(region("N", "Near", box(0, 0, 10, 10)));
    g.regions.push_back(region("F", "Far", box(170, 0, 179, 10)));
    ChoroplethOptions o;
    o.projection.kind = MapProjectionKind::Orthographic;
    o.padding = 0.0f;
    const ChoroplethLayout l = layout_choropleth(g, {{"N", 1.0}, {"F", 2.0}}, o, {0, 0, 200, 200});
    expect(l.regions[0].visible && !l.regions[1].visible && l.regions[1].polygons.empty(),
           "the far side of the globe is hidden");
    expect(choropleth_navigate(l, kMatrixNone, MapNavDirection::Next) == 0,
           "keyboard skips hidden regions");
    expect(layout_map_bubbles(l).size() == 1, "hidden regions get no bubble");
    expect(choropleth_region_at(l, {100, 100}) != 1, "hit testing ignores hidden regions");
}

} // namespace

int main() {
    fills_and_geometry();
    hit_testing();
    keyboard();
    bubbles_and_table();
    globe();
    return finish("chart_map_choropleth");
}
