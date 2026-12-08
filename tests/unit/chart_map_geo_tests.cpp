// SPDX-License-Identifier: MIT
// Geometry registry, data join with diagnostics and fuzzy matching, and drilldown state
// (docs/design/chart-map-family.md sections 3 and 7).

#include "chart_map_support.hpp"
#include "tessera/ui/chart/chart_map_drill.hpp"
#include "tessera/ui/chart/chart_map_geo.hpp"

#include <limits>
#include <vector>

namespace {

using namespace tessera::ui::chart;
using tessera::test::chart_map::box;
using tessera::test::chart_map::expect;
using tessera::test::chart_map::finish;
using tessera::test::chart_map::grid_geometry;
using tessera::test::chart_map::near;
using tessera::test::chart_map::region;

void registry() {
    MapGeometryRegistry reg;
    std::vector<MatrixDiagnostic> diags;
    expect(reg.register_geometry(grid_geometry(), &diags) && diags.empty(),
           "a valid pack registers");
    expect(reg.find("grid") != nullptr && reg.find("nope") == nullptr && reg.size() == 1,
           "lookup by id");
    expect(!reg.register_geometry(grid_geometry(), &diags) && diags.size() == 1 &&
               diags[0].code == kMapGeometry,
           "a duplicate id is rejected with a diagnostic");

    MapGeometry no_attr = grid_geometry();
    no_attr.id = "no-attr";
    no_attr.attribution.clear();
    expect(!reg.register_geometry(no_attr, &diags), "a pack without provenance is rejected");

    MapGeometry dup_key = grid_geometry();
    dup_key.id = "dup-key";
    dup_key.regions.push_back(region("A", "Again", box(0, 0, 1, 1)));
    expect(!reg.register_geometry(dup_key, &diags), "duplicate region keys are rejected");

    MapGeometry thin = grid_geometry();
    thin.id = "thin";
    thin.regions[0].polygons[0].rings[0].resize(2);
    expect(!reg.register_geometry(thin, &diags), "an outer ring needs three points");

    MapGeometry nan = grid_geometry();
    nan.id = "nan";
    nan.regions[0].polygons[0].rings[0][0].lat = std::numeric_limits<double>::quiet_NaN();
    expect(!reg.register_geometry(nan, nullptr),
           "a non-finite vertex is rejected (no diagnostics sink is fine)");

    MapGeometry nameless;
    expect(!reg.register_geometry(nameless, &diags), "an empty id is rejected");
    expect(reg.size() == 1, "rejected packs are not stored");
    expect(map_region_index(grid_geometry(), "B") == 1 &&
               map_region_index(grid_geometry(), "Q") == kMatrixNone,
           "region index by key");
    expect(map_geometry_points(grid_geometry()).size() == 12, "outer-ring vertices for fitting");
}

void join() {
    const MapGeometry g = grid_geometry();
    const std::vector<MapDatum> data{{"A", 1.0},
                                     {"B", 3.0},
                                     {"Z", 5.0},
                                     {"A", 9.0},
                                     {"C", std::numeric_limits<double>::quiet_NaN()}};
    const MapJoin j = map_join(g, data);
    expect(j.region_of_datum.size() == 5 && j.region_of_datum[0] == 0 &&
               j.region_of_datum[1] == 1 && j.region_of_datum[2] == kMatrixNone &&
               j.region_of_datum[3] == kMatrixNone && j.region_of_datum[4] == kMatrixNone,
           "datum to region");
    expect(j.datum_of_region[0] == 0 && j.datum_of_region[1] == 1 &&
               j.datum_of_region[2] == kMatrixNone,
           "region to datum; the first duplicate wins");
    expect(j.diagnostics.size() == 3 && j.diagnostics[0].code == kMapJoinUnmatched &&
               j.diagnostics[1].code == kMapJoinDuplicate && j.diagnostics[2].code == kMapValue,
           "unmatched, duplicate and value diagnostics, in data order");
    expect(j.diagnostics[0].path == "data[2].key", "the diagnostic path names the datum");

    MapGeometry named = g;
    named.regions[1].name = "New B-land";
    const std::vector<MapDatum> loose{{"a", 1.0}, {"new bland", 2.0}};
    const MapJoin exact = map_join(named, loose);
    expect(exact.diagnostics.size() == 2 && exact.diagnostics[0].code == kMapJoinUnmatched,
           "no fuzzy join unless asked for");
    MapJoinOptions fuzzy;
    fuzzy.fuzzy = true;
    const MapJoin f = map_join(named, loose, fuzzy);
    expect(f.region_of_datum[0] == 0 && f.region_of_datum[1] == 1,
           "fuzzy joins on key case and on the folded name");
    expect(f.diagnostics.size() == 2 && f.diagnostics[0].code == kMapJoinFuzzy,
           "a fuzzy match is never silent");
}

void drill() {
    MapGeometryRegistry reg;
    MapGeometry world;
    world.id = "world";
    world.attribution = "test";
    world.regions.push_back(region("A", "Alpha land", box(0, 0, 10, 10), "a-sub"));
    world.regions.push_back(region("B", "Beta land", box(10, 0, 20, 10)));
    world.regions.push_back(region("C", "Gamma land", box(0, 10, 10, 20), "missing"));
    MapGeometry sub;
    sub.id = "a-sub";
    sub.attribution = "test";
    sub.regions.push_back(region("A1", "Alpha one", box(0, 0, 5, 5)));
    expect(reg.register_geometry(world) && reg.register_geometry(sub), "fixtures register");

    MapDrillState s("world", "World");
    std::vector<MatrixDiagnostic> diags;
    expect(s.at_root() && s.current_geometry() == "world" && s.crumbs().size() == 1,
           "starts at the root");
    expect(!s.drill(reg, "B", &diags) && diags.size() == 1 && diags[0].code == kMapDrill,
           "a leaf cannot be opened");
    expect(!s.drill(reg, "C", &diags), "an unregistered child cannot be opened");
    expect(!s.drill(reg, "Q", &diags) && diags.size() == 3, "an unknown region cannot be opened");
    expect(s.at_root(), "failures leave the state unchanged");
    expect(s.drill(reg, "A") && !s.at_root() && s.current_geometry() == "a-sub",
           "drill into a region");
    expect(s.crumbs().size() == 2 && s.crumbs()[1].label == "Alpha land" &&
               s.crumbs()[1].region_key == "A",
           "the breadcrumb records the region");
    expect(s.up() && s.at_root() && !s.up(), "up returns to the root and stops there");
    expect(s.drill(reg, "A") && map_drill_key(s, MapDrillKey::Escape) && s.at_root(),
           "Escape goes up");
    expect(s.drill(reg, "A") && map_drill_key(s, MapDrillKey::Backspace) && s.at_root(),
           "Backspace goes up");
    expect(s.drill(reg, "A") && map_drill_key(s, MapDrillKey::Home) && s.at_root(),
           "Home returns to the root");
    expect(!map_drill_key(s, MapDrillKey::Home), "Home at the root does nothing");
    expect(!s.to_crumb(5), "a crumb out of range is refused");
    expect(s.drill(reg, "A") && s.to_crumb(1) && s.crumbs().size() == 2,
           "jumping to the current crumb keeps it");
}

void zoom() {
    const tessera::rendering::rhi::Rect from{0, 0, 100, 100};
    const tessera::rendering::rhi::Rect to{20, 40, 50, 25};
    const auto a = map_zoom_rect(from, to, 0.0);
    const auto b = map_zoom_rect(from, to, 1.0);
    const auto m = map_zoom_rect(from, to, 0.5);
    expect(near(a.x, 0) && near(a.width, 100), "t = 0 is the start");
    expect(near(b.x, 20) && near(b.y, 40) && near(b.width, 50) && near(b.height, 25),
           "t = 1 is the target");
    expect(near(m.x, 10) && near(m.width, 75), "smoothstep is symmetric at 0.5");
    expect(near(map_zoom_rect(from, to, 7.0).x, 20), "t is clamped");
    expect(near(map_zoom_progress(50.0, 100.0), 0.5), "progress over a duration");
    expect(near(map_zoom_progress(10.0, 0.0), 1.0),
           "a zero duration (reduced motion) completes at once");
}

} // namespace

int main() {
    registry();
    join();
    drill();
    zoom();
    return finish("chart_map_geo");
}
