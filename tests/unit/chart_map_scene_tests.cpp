// SPDX-License-Identifier: MIT
// Map chart scene (docs/design/chart-map-family.md section 9): the sample pack, choropleth, bubble,
// tile and arc scenes, the legend, hit testing, keyboard neighbours, text and right-to-left.

#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_map.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
using namespace tessera::ui::chart;
using tessera::test::chart_text::BlockBackend;

int g_failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

BlockBackend g_backend;
const MapPack& pack() {
    return *map_sample_pack();
}

MapSpec choropleth() {
    MapSpec s;
    s.kind = MapKind::Choropleth;
    s.options.title = "Visits";
    s.data = {{"ALD", 10}, {"BRN", 40}, {"COR", 25}, {"DUN", 5}, {"EMB", 60},
              {"FAL", 33}, {"GLE", 12}, {"HAR", 48}, {"IVY", 20}};
    return s;
}

MapScene scene_of(const MapSpec& spec, bool text = true, std::uint32_t w = 400,
                  std::uint32_t h = 300) {
    MapDrillState drill(spec.geometry, "Isles");
    ChartTextContext ctx;
    if (text) {
        ctx = ChartTextContext{&g_backend, 1.0f};
    }
    return build_map_scene(spec, pack(), drill, w, h, ctx);
}

const MapItem* find(const MapScene& s, const char* id, MapItemKind kind = MapItemKind::Region) {
    for (const MapItem& it : s.items) {
        if (it.id == id && it.kind == kind) {
            return &it;
        }
    }
    return nullptr;
}

std::size_t index_of(const MapScene& s, const char* id) {
    for (std::size_t i = 0; i < s.items.size(); ++i) {
        if (s.items[i].id == id) {
            return i;
        }
    }
    return kMatrixNone;
}

void test_pack() {
    const MapPack& p = pack();
    const MapGeometry* isles = p.geometries.find("isles");
    expect(isles != nullptr && isles->regions.size() == 9, "nine regions");
    expect(p.geometries.find("isles-ald") != nullptr &&
               p.geometries.find("isles-ald")->regions.size() == 4,
           "the child geometry has four districts");
    expect(isles->regions[0].child_geometry == "isles-ald", "ALD drills into isles-ald");
    expect(isles->regions[2].polygons.size() == 2, "COR has an island");
    expect(isles->regions[4].polygons[0].rings.size() == 2, "EMB has a lake");
    expect(p.layouts.find("isles-hex") != nullptr && p.layouts.find("isles-pixel") != nullptr,
           "both tile layouts are registered");
    expect(p.place("port-ald") != nullptr && p.place("nowhere") == nullptr, "places by key");
    expect(map_sample_pack().get() == map_sample_pack().get(), "the pack is built once");
    const MapLonLat c = map_region_center(isles->regions[1]);
    expect(c.lon > -12 && c.lon < 12 && c.lat > 8 && c.lat < 20, "region centre inside its cell");
}

void test_choropleth() {
    const MapScene s = scene_of(choropleth());
    expect(s.items.size() == 9, "one item per region");
    expect(!s.empty && !s.loading && !s.tiles, "a boundary map with data");
    expect(s.min == 5.0 && s.max == 60.0, "scale extent from the data");
    const MapItem* lo = find(s, "DUN");
    const MapItem* hi = find(s, "EMB");
    expect(lo != nullptr && hi != nullptr && lo->fill.b > hi->fill.b, "low is lighter than high");
    expect(hi->value_text == "60" && hi->has_value, "value text");
    expect(find(s, "ALD")->drillable && !find(s, "BRN")->drillable, "only ALD drills");
    expect(!s.legend.empty(), "a legend");
    bool bar = false;
    bool min_text = false;
    for (const MapLegendEntry& e : s.legend) {
        bar = bar || (e.text.empty() && e.swatch.width > 0);
        min_text = min_text || e.text == "5";
    }
    expect(bar && min_text, "a gradient bar with the minimum label");
    expect(!s.labels.empty() && s.labels[0].text == "Visits", "the title is a label");
    expect(s.plot.bottom() <= 300.0f - 20.0f, "the legend reserves room under the plot");
    const MapScene bare = scene_of(choropleth(), false);
    expect(bare.legend.empty() && bare.labels.empty(), "no text backend: marks only");

    MapSpec ranged = choropleth();
    ranged.options.scale.use_ranges = true;
    ranged.options.scale.ranges = {{0, 29, {200, 220, 255, 255}, "low"},
                                   {30, 100, {20, 60, 160, 255}, "high"}};
    const MapScene r = scene_of(ranged);
    std::size_t chips = 0;
    for (const MapLegendEntry& e : r.legend) {
        chips += e.text == "low" || e.text == "high" ? 1 : 0;
    }
    expect(chips == 2, "range legend chips");

    MapSpec joined = choropleth();
    joined.data.push_back({"ZZZ", 1});
    joined.data.push_back({"ALD", 99});
    const auto diagnostics = validate_map_spec(joined, pack());
    expect(diagnostics.size() == 2, "unmatched and duplicate keys are diagnostics");
    expect(scene_of(joined).items.size() == 9 && find(scene_of(joined), "ALD")->value == 10.0,
           "diagnostics never gate; the first datum wins");

    MapSpec unknown = choropleth();
    unknown.geometry = "atlantis";
    expect(scene_of(unknown).items.empty() && !validate_map_spec(unknown, pack()).empty(),
           "an unknown geometry is a diagnostic");
}

void test_states() {
    MapSpec empty = choropleth();
    empty.data.clear();
    expect(scene_of(empty).empty, "no data is the empty state");
    empty.options.no_data_enabled = false;
    expect(!scene_of(empty).empty, "the empty state can be turned off");
    MapSpec loading = choropleth();
    loading.options.loading = true;
    const MapScene s = scene_of(loading);
    expect(s.loading && !s.empty && s.legend.empty(), "loading: no legend, not empty");
}

void test_bubbles() {
    MapSpec s;
    s.kind = MapKind::Bubble;
    s.data = {{"ALD", 100}, {"BRN", 25}, {"port-emb", 400}, {"COR", 0}, {"DUN", -4}};
    const MapScene sc = scene_of(s);
    std::vector<const MapItem*> bubbles;
    for (const MapItem& it : sc.items) {
        if (it.kind == MapItemKind::Bubble) {
            bubbles.push_back(&it);
        }
    }
    expect(bubbles.size() == 3, "only positive values get a bubble, places included");
    expect(bubbles.size() == 3 && bubbles[0]->value == 400.0 &&
               bubbles[0]->title == "Embervale Cove",
           "largest first, a place datum anchors at the place");
    expect(bubbles.size() == 3 && std::fabs(bubbles[0]->radius - 24.0f) < 0.01f &&
               std::fabs(bubbles[1]->radius - 12.0f) < 0.01f &&
               std::fabs(bubbles[2]->radius - 6.0f) < 0.01f,
           "area-proportional radii (sqrt)");
    bool circles = false;
    for (const MapLegendEntry& e : sc.legend) {
        circles = circles || e.shape == MapLegendEntry::Shape::Circle;
    }
    expect(circles, "a bubble size legend");
    const MapItem* ald = find(sc, "ALD", MapItemKind::Region);
    expect(ald != nullptr && ald->fill.r == 222, "regions stay neutral under bubbles");
}

void test_tiles() {
    MapSpec s = choropleth();
    s.options.layout = MapLayout::Hex;
    MapScene hex = scene_of(s);
    expect(hex.tiles && find(hex, "BRN")->tile.size() == 6, "hex cells have six points");
    expect(find(hex, "BRN")->tile_center.x > find(hex, "ALD")->tile_center.x,
           "cells follow the table columns");
    s.options.layout = MapLayout::Pixel;
    MapScene px = scene_of(s);
    expect(px.tiles && find(px, "BRN")->tile.size() == 4, "pixel cells are squares");
    s.options.tile_layout = "missing";
    expect(!scene_of(s).tiles, "an unknown layout falls back to the boundary map");
    MapDrillState drill("isles", "Isles");
    expect(drill.drill(pack().geometries, "ALD"), "drill");
    s.options.tile_layout.clear();
    s.options.layout = MapLayout::Hex;
    const MapScene child = build_map_scene(s, pack(), drill, 400, 300, {});
    expect(!child.tiles && child.geometry == "isles-ald" && child.items.size() == 4,
           "a child geometry without a table stays a boundary map");
}

void test_arcs() {
    MapSpec s;
    s.kind = MapKind::Arcs;
    s.flows = {{"port-ald", "port-ivy", 100, "", false, {}},
               {"port-brn", "port-gle", 25, "Light route", true, {}},
               {"port-ald", "ZZZ", 1, "", false, {}},
               {"port-cor", "port-emb", 50, "", false, {{12.0, 16.0}}}};
    const MapScene sc = scene_of(s);
    std::size_t arcs = 0;
    std::size_t markers = 0;
    for (const MapItem& it : sc.items) {
        arcs += it.kind == MapItemKind::Arc ? 1 : 0;
        markers += it.kind == MapItemKind::Marker ? 1 : 0;
    }
    expect(arcs == 3 && markers == 6, "three arcs and one marker per distinct end");
    expect(!sc.diagnostics.empty() && sc.diagnostics[0].code == kMapJoinUnmatched,
           "an unknown end is a diagnostic");
    const MapItem* a =
        &sc.items[std::find_if(sc.items.begin(), sc.items.end(),
                               [](const MapItem& i) { return i.kind == MapItemKind::Arc; }) -
                  sc.items.begin()];
    expect(a->width > 3.0f && a->length > 50.0 && !a->pieces.empty(),
           "an arc has width and length");
    expect(a->width > find(sc, "port-brn>port-gle", MapItemKind::Arc)->width,
           "wider for the larger flow");
    expect(find(sc, "port-brn>port-gle", MapItemKind::Arc)->title == "Light route", "named flow");
    expect(sc.legend.size() == 1 && sc.legend[0].shape == MapLegendEntry::Shape::Line,
           "one line legend entry");

    // A route across the antimeridian is cut: two pieces, none jumping across the picture.
    auto custom = std::make_shared<MapPack>();
    MapGeometry world;
    world.id = "world";
    world.attribution = "test";
    world.regions.push_back(
        {"W", "West", {MapPolygon{{{{-179, -20}, {-100, -20}, {-100, 20}, {-179, 20}}}}}, {}});
    world.regions.push_back(
        {"E", "East", {MapPolygon{{{{100, -20}, {179, -20}, {179, 20}, {100, 20}}}}}, {}});
    (void)custom->geometries.register_geometry(world);
    custom->places = {{"p", "P", {170, 5}}, {"q", "Q", {-170, 5}}};
    MapSpec w;
    w.kind = MapKind::Arcs;
    w.geometry = "world";
    w.options.projection.kind = MapProjectionKind::Equirectangular;
    w.flows = {{"p", "q", 1, "", false, {}}};
    MapDrillState drill("world", "World");
    const MapScene cut = build_map_scene(w, *custom, drill, 400, 300, {});
    const MapItem* arc = find(cut, "p>q", MapItemKind::Arc);
    expect(arc != nullptr && arc->pieces.size() == 2, "the antimeridian cuts the arc in two");
    bool no_jump = arc != nullptr;
    for (const auto& piece : arc->pieces) {
        for (std::size_t i = 1; i < piece.size(); ++i) {
            no_jump = no_jump && std::fabs(piece[i].x - piece[i - 1].x) < 100.0f;
        }
    }
    expect(no_jump, "no segment spans the picture");
}

void test_hit_and_nav() {
    MapSpec b = choropleth();
    const MapScene s = scene_of(b);
    for (const MapItem& it : s.items) {
        const std::size_t hit = map_hit_test(s, it.center);
        expect((hit != kMatrixNone && s.items[hit].id == it.id) || it.id == "EMB",
               "the centroid of a region hits it");
    }
    expect(map_hit_test(s, {1.0f, 1.0f}) == kMatrixNone, "a corner hits nothing");
    const std::size_t ald = index_of(s, "ALD");
    const std::size_t right = s.items[ald].nav[1];
    expect(right != kMatrixNone && s.items[right].center.x > s.items[ald].center.x,
           "right neighbour");
    expect(s.items[ald].nav[0] == kMatrixNone && s.items[ald].nav[2] == kMatrixNone,
           "nothing left of or above the north-west region");
    const std::size_t down = s.items[ald].nav[3];
    expect(down != kMatrixNone && s.items[down].center.y > s.items[ald].center.y, "down neighbour");

    // The lake of EMB is a hole.
    const MapItem* emb = find(s, "EMB");
    const auto& lake = emb->polygons[0][1];
    float cx = 0, cy = 0;
    for (const auto& p : lake) {
        cx += p.x / 4;
        cy += p.y / 4;
    }
    expect(map_hit_test(s, {cx, cy}) == kMatrixNone, "a hole is not hit");

    MapSpec hx = choropleth();
    hx.options.layout = MapLayout::Hex;
    const MapScene t = scene_of(hx);
    const MapItem* brn = find(t, "BRN");
    expect(map_hit_test(t, brn->tile_center, 1.0f) == index_of(t, "BRN"),
           "a tile is hit at morph 1");

    MapSpec bub;
    bub.kind = MapKind::Bubble;
    bub.data = {{"ALD", 100}};
    const MapScene bs = scene_of(bub);
    const MapItem* bubble = find(bs, "ALD", MapItemKind::Bubble);
    expect(bs.items[map_hit_test(bs, bubble->center)].kind == MapItemKind::Bubble,
           "a bubble is on top of its region");
}

void test_text_and_rtl() {
    MapSpec b = choropleth();
    const MapScene s = scene_of(b);
    expect(map_tooltip_lines(s, index_of(s, "ALD")).size() == 3 &&
               map_tooltip_lines(s, index_of(s, "ALD"))[1] == "10" &&
               map_tooltip_lines(s, index_of(s, "ALD"))[2] == "Click to open",
           "tooltip: name, value, drill hint");
    expect(map_item_text(s, index_of(s, "EMB")) == "Embervale: 60", "live text");
    expect(map_tooltip_lines(s, 9999).empty(), "no item no lines");
    b.data = {{"BRN", 7}};
    const MapDataTable table = map_data_table(b, pack());
    expect(table.rows.size() == 9 && table.rows[0][0] == "Aldmoor" && table.rows[0][2].empty() &&
               table.rows[1][2] == "7",
           "the table lists every region sorted by name, no data blank");
    expect(describe_map(b, pack()).find("Brennick 7") != std::string::npos &&
               describe_map(b, pack()).find("Aldmoor no data") != std::string::npos,
           "the description reads the values");

    MapSpec r = choropleth();
    r.options.rtl = true;
    const MapScene m = scene_of(r);
    const MapScene n = scene_of(choropleth());
    const MapItem* a = find(m, "ALD");
    const MapItem* c = find(n, "ALD");
    expect(std::fabs(a->center.x + c->center.x - 400.0f) < 0.01f && a->center.y == c->center.y,
           "RTL mirrors about the vertical axis");
    expect(m.items[index_of(m, "ALD")].nav[0] == index_of(m, "BRN") &&
               m.items[index_of(m, "ALD")].nav[1] == kMatrixNone,
           "RTL swaps the keyboard sides");
}

void test_drill_crumbs() {
    MapSpec s = choropleth();
    s.data = {{"ALD-1", 3}, {"ALD-2", 9}, {"ALD-3", 6}, {"ALD-4", 1}};
    MapDrillState drill("isles", "Isles");
    expect(drill.drill(pack().geometries, "ALD"), "drill");
    const MapScene sc =
        build_map_scene(s, pack(), drill, 400, 300, ChartTextContext{&g_backend, 1.0f});
    expect(sc.geometry == "isles-ald" && sc.items.size() == 4, "the child geometry");
    expect(sc.crumbs.size() == 1 && sc.crumbs[0].text == "Isles" && sc.crumbs[0].index == 0,
           "a crumb for the root, the current level is plain text");
    expect(find(sc, "ALD-2")->value == 9.0, "data joins on the child keys");
}

} // namespace

int main() {
    test_pack();
    test_choropleth();
    test_states();
    test_bubbles();
    test_tiles();
    test_arcs();
    test_hit_and_nav();
    test_text_and_rtl();
    test_drill_crumbs();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("chart_map_scene: ok\n");
    return 0;
}
