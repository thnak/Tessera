// SPDX-License-Identifier: MIT
// Map chart raster (docs/design/chart-map-family.md section 9): reveal, update, morph, drilldown
// zoom, camera, hover, keyboard, flow beads, states, reduced motion and idle, over a recording
// rasterizer (pixels: golden).

#include "chart_anim_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_map_raster.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
using namespace tessera::ui::chart;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::fingerprint;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::RecordingRasterizer;
using tessera::test::chart_text::BlockBackend;

BlockBackend g_backend;

ChartAnimationOptions anim() {
    ChartAnimationOptions o;
    o.enabled = true;
    o.speed_ms = 400.0;
    o.dynamic_speed_ms = 200.0;
    o.hover_ms = 100.0;
    o.gradually_delay_ms = 50.0;
    return o;
}

MapSpec spec(MapKind kind = MapKind::Choropleth, bool animated = false) {
    MapSpec s;
    s.kind = kind;
    if (animated) {
        s.options.animations = anim();
    }
    s.data = {{"ALD", 10}, {"BRN", 40}, {"COR", 25}, {"DUN", 5}, {"EMB", 60},
              {"FAL", 33}, {"GLE", 12}, {"HAR", 48}, {"IVY", 20}};
    if (kind == MapKind::Arcs) {
        s.data.clear();
        s.flows = {{"port-ald", "port-ivy", 100, "", false, {}},
                   {"port-brn", "port-gle", 40, "", false, {}}};
    }
    return s;
}

MapConfig config(MapSpec s, bool text = false) {
    MapConfig c;
    c.width = 400;
    c.height = 300;
    c.spec = std::move(s);
    c.background = {255, 255, 255, 255};
    if (text) {
        c.text = ChartTextContext{&g_backend, 1.0f};
    }
    return c;
}

void run_to_end(MapChartRaster& r, int max_steps = 400) {
    for (int i = 0; i < max_steps && r.animating(); ++i) {
        (void)r.advance(16.0);
        (void)r.update();
    }
}

const MapItem* find(const MapChartRaster& r, const char* id) {
    for (const MapItem& it : r.scene().items) {
        if (it.id == id) {
            return &it;
        }
    }
    return nullptr;
}

std::vector<float> last_frame(RecordingRasterizer& rec, MapChartRaster& r) {
    rec.clear();
    r.invalidate();
    (void)r.update();
    return fingerprint(rec.drawn);
}

void test_basics() {
    RecordingRasterizer rec;
    bool threw = false;
    try {
        MapConfig bad = config(spec());
        bad.width = 0;
        MapChartRaster r(rec, bad);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "a zero size throws");
    MapChartRaster r(rec, config(spec(), true));
    const ChartRasterUpdate u = r.update();
    expect(u.changed && u.full && u.band_count == 1, "the first update draws everything");
    expect(!r.update().changed, "an unchanged map redraws nothing");
    expect(rec.drawn.size() > 9, "regions, legend and ring were drawn");
    expect(!r.animating() && !r.advance(16.0), "a static map is idle: no wake, no change");
    expect(r.describe().find("Choropleth map of isles") == 0, "a text alternative");
    expect(r.data_table().rows.size() == 9, "a data table");
}

void test_reveal() {
    RecordingRasterizer rec;
    MapChartRaster r(rec, config(spec(MapKind::Choropleth, true)));
    (void)r.update();
    expect(r.animating(), "the reveal runs");
    const std::vector<float> first = fingerprint(rec.drawn);
    (void)r.advance(100.0);
    rec.clear();
    (void)r.update();
    expect(fingerprint(rec.drawn) != first, "the picture moves during the reveal");
    run_to_end(r);
    expect(!r.animating(), "the reveal ends");
    RecordingRasterizer still;
    MapChartRaster plain(still, config(spec()));
    (void)plain.update();
    expect(last_frame(rec, r) == last_frame(still, plain),
           "the last frame is the never-animated frame");
    RecordingRasterizer rec2;
    MapChartRaster reduced(rec2, config(spec(MapKind::Choropleth, true)));
    reduced.set_reduced_motion(true);
    (void)reduced.update();
    expect(!reduced.animating(), "reduced motion shows the end state at once");
    expect(last_frame(rec2, reduced) == last_frame(still, plain), "and it is the final picture");
}

void test_update_and_morph() {
    RecordingRasterizer rec;
    MapChartRaster r(rec, config(spec(MapKind::Choropleth, true)));
    (void)r.update();
    run_to_end(r);
    MapSpec next = r.spec();
    next.data[0].value = 55;
    r.set_spec(next);
    (void)r.update();
    expect(r.animating(), "a data update blends the fills");
    run_to_end(r);
    expect(!r.animating(), "and ends");

    next.options.layout = MapLayout::Hex;
    r.set_spec(next);
    (void)r.update();
    expect(r.scene().tiles && r.morph() == 0.0f && r.animating(),
           "a layout change starts the morph");
    (void)r.advance(100.0);
    expect(r.morph() > 0.2f && r.morph() < 0.8f, "the morph is part way");
    run_to_end(r);
    expect(r.morph() == 1.0f && !r.animating(), "the morph lands on the cells");
    expect(r.set_hover_point(r.scene().items[1].tile_center), "a cell is hovered at morph 1");
    next.options.layout = MapLayout::Boundary;
    r.set_spec(next);
    (void)r.update();
    run_to_end(r);
    expect(r.morph() == 0.0f, "and back to boundaries");
}

using tessera::rendering::path::PointF;

void test_drilldown() {
    RecordingRasterizer rec;
    MapChartRaster r(rec, config(spec(MapKind::Choropleth, true), true));
    (void)r.update();
    run_to_end(r);
    expect(r.scene().crumbs.empty() && r.drill().at_root(), "no breadcrumb at the root");
    const PointF leaf = find(r, "BRN")->center;
    expect(r.click(leaf).kind == MapClick::Kind::Select && r.selection().size() == 1,
           "a leaf region is selected by a click");
    expect(r.click(leaf).kind == MapClick::Kind::Deselect && r.selection().empty(),
           "and deselected by the next");
    const MapClick opened = r.click(find(r, "ALD")->center);
    expect(opened.kind == MapClick::Kind::Drill && opened.key == "ALD", "ALD drills");
    (void)r.update();
    expect(r.scene().geometry == "isles-ald" && r.scene().items.size() == 4, "the child map");
    expect(r.animating(), "the zoom runs");
    const std::vector<float> start = fingerprint(rec.drawn);
    (void)r.advance(100.0);
    rec.clear();
    (void)r.update();
    expect(fingerprint(rec.drawn) != start, "the picture zooms");
    run_to_end(r);
    expect(!r.animating() && r.scene().crumbs.size() == 1, "the zoom ends with a breadcrumb");

    // Back up through the breadcrumb.
    const MapCrumb crumb = r.scene().crumbs[0];
    const MapClick up = r.click({crumb.rect.x + 2.0f, crumb.rect.y + 2.0f});
    expect(up.kind == MapClick::Kind::Crumb, "the crumb is clickable");
    (void)r.update();
    expect(r.scene().geometry == "isles" && r.animating(), "back at the root, zooming out");
    run_to_end(r);
    expect(r.drill().at_root() && !r.animating(), "settled at the root");
    expect(!r.drill_up(), "nothing above the root");

    // No animation: the drill is immediate and the keyboard works.
    RecordingRasterizer rec2;
    MapChartRaster k(rec2, config(spec()));
    (void)k.update();
    expect(k.key(ChartKey::Right).moved && k.focused() != kMatrixNone, "an arrow focuses a region");
    expect(k.key(ChartKey::Home).moved || k.focused() == 0, "Home");
    (void)k.key(ChartKey::Home);
    const MapItem& focus = k.scene().items[k.focused()];
    expect(focus.id == "ALD", "Home is the first region");
    expect(k.live_text() == "Aldmoor: 10", "the live text");
    const ChartKeyNavResult enter = k.key(ChartKey::Enter);
    expect(enter.activated, "Enter on a drillable region opens it");
    (void)k.update();
    expect(k.scene().geometry == "isles-ald" && !k.animating(), "immediately without animation");
    expect(k.drill_key(MapDrillKey::Home) && k.drill().at_root(), "Home returns to the root");
    (void)k.update();
    (void)k.key(ChartKey::Right);
    expect(k.key(ChartKey::Escape).moved && k.focused() == kMatrixNone, "Escape clears the focus");
}

void test_camera_and_hover() {
    RecordingRasterizer rec;
    MapChartRaster r(rec, config(spec(), true));
    (void)r.update();
    const PointF c = find(r, "FAL")->center;
    expect(r.zoom_by(c, 2.0) && r.zoom() == 2.0f, "zoom in (no animation: at once)");
    expect(r.set_hover_point(c) && r.hovered() != kMatrixNone, "hover follows the camera");
    expect(r.scene().items[r.hovered()].id == "FAL", "the zoom is about the anchor");
    expect(!r.tooltip_lines().empty() && r.tooltip_lines()[0] == "Falmere", "tooltip lines");
    (void)r.update();
    expect(r.pan_by(30.0f, 0.0f), "pan");
    expect(r.pan_by(5000.0f, 0.0f), "pan is clamped but still moves");
    expect(!r.pan_by(1000.0f, 0.0f), "at the limit it does not move");
    r.reset_view();
    expect(r.zoom() == 1.0f, "reset");
    expect(!r.zoom_by(c, 0.5), "cannot zoom out past the whole map");
    expect(r.clear_hover() && !r.clear_hover(), "clear hover");
    MapSpec no_zoom = spec();
    no_zoom.options.zoom = false;
    r.set_spec(no_zoom);
    (void)r.update();
    expect(!r.zoom_by(c, 2.0), "zoom can be turned off");
    MapSpec quiet = spec();
    quiet.options.tooltip = false;
    r.set_spec(quiet);
    (void)r.update();
    (void)r.set_hover_point(find(r, "FAL")->center);
    expect(r.tooltip_lines().empty(), "tooltips can be turned off");

    // An animated camera moves over time and ends exactly on the target.
    RecordingRasterizer rec2;
    MapChartRaster a(rec2, config(spec(MapKind::Choropleth, true)));
    (void)a.update();
    run_to_end(a);
    expect(a.zoom_by(c, 4.0) && a.animating() && a.zoom() == 1.0f, "an animated zoom starts");
    run_to_end(a);
    expect(a.zoom() == 4.0f && !a.animating(), "and lands on the target");
}

void test_arcs_and_beads() {
    RecordingRasterizer rec;
    MapChartRaster r(rec, config(spec(MapKind::Arcs, true)));
    (void)r.update();
    expect(r.animating(), "the arcs draw themselves");
    (void)r.advance(100.0);
    rec.clear();
    (void)r.update();
    const auto partial = fingerprint(rec.drawn);
    run_to_end(r, 60);
    expect(r.animating(), "flow beads keep the map animating");
    rec.clear();
    (void)r.advance(500.0);
    (void)r.update();
    const auto a = fingerprint(rec.drawn);
    rec.clear();
    (void)r.advance(500.0);
    (void)r.update();
    expect(a != fingerprint(rec.drawn) && a != partial, "the beads move");
    r.set_reduced_motion(true);
    expect(!r.animating() && !r.advance(500.0), "reduced motion parks the beads: idle");
    MapSpec off = spec(MapKind::Arcs, true);
    off.options.flow_beads = false;
    RecordingRasterizer rec2;
    MapChartRaster q(rec2, config(off));
    (void)q.update();
    run_to_end(q, 60);
    expect(!q.animating(), "without beads the map settles");
    MapSpec still = spec(MapKind::Arcs);
    RecordingRasterizer rec3;
    MapChartRaster p(rec3, config(still));
    (void)p.update();
    expect(!p.animating(), "animations off: arcs and beads are static");
    const MapItem* arc = find(p, "port-ald>port-ivy");
    expect(arc != nullptr && p.set_hover_point(arc->center), "an arc is hovered at its middle");
    expect(p.tooltip_lines()[0] == "Aldmoor Quay to Ivywick Harbour",
           "the arc tooltip names its ends");
    expect(p.data_table().header[0] == "From" && p.data_table().rows.size() == 2, "arc table");
}

void test_states() {
    MapSpec loading = spec(MapKind::Choropleth, true);
    loading.options.loading = true;
    RecordingRasterizer rec;
    MapChartRaster r(rec, config(loading, true));
    (void)r.update();
    run_to_end(r, 100);
    expect(r.scene().loading && r.animating(), "the skeleton pulses");
    rec.clear();
    (void)r.advance(300.0);
    (void)r.update();
    const auto a = fingerprint(rec.drawn);
    rec.clear();
    (void)r.advance(300.0);
    (void)r.update();
    expect(a != fingerprint(rec.drawn), "the pulse changes the fill");
    r.set_reduced_motion(true);
    expect(!r.animating(), "reduced motion holds the skeleton still");
    MapSpec empty = spec();
    empty.data.clear();
    RecordingRasterizer rec2;
    MapChartRaster e(rec2, config(empty, true));
    (void)e.update();
    expect(e.scene().empty && !e.animating(), "the empty state is static");
}

void test_cluster_expand() {
    RecordingRasterizer rec;
    MapSpec s;
    s.kind = MapKind::Bubble;
    s.data = {{"port-ald", 10}, {"port-gle", 30}, {"port-brn", 5},
              {"port-emb", 8},  {"port-cor", 4},  {"port-ivy", 9}};
    s.options.cluster.enabled = true;
    s.options.cluster.cell = 220.0f;
    s.options.max_zoom = 16.0f;
    MapChartRaster r(rec, config(s, true));
    (void)r.update();
    std::size_t clusters = 0;
    std::size_t biggest = kMatrixNone;
    for (std::size_t i = 0; i < r.scene().items.size(); ++i) {
        const MapItem& it = r.scene().items[i];
        if (it.kind == MapItemKind::Bubble && it.count > 1) {
            ++clusters;
            if (biggest == kMatrixNone || it.count > r.scene().items[biggest].count) {
                biggest = i;
            }
        }
    }
    expect(clusters >= 1, "nearby harbours fold into a cluster");
    const std::size_t before = r.scene().items.size();
    const MapItem at = r.scene().items[biggest];
    const MapClick c = r.click(at.center);
    expect(c.kind == MapClick::Kind::Expand && r.zoom() == 2.0f, "a click on a cluster zooms in");
    expect(r.selection().empty(), "the click did not select it");
    (void)r.update();
    expect(r.scene().items.size() > before, "the same places bin finer after the zoom");
    r.reset_view();
    (void)r.update();
    expect(r.scene().items.size() == before, "reset returns to the coarse clusters");
    // Keyboard: Enter on a focused cluster expands it too.
    for (std::size_t i = 0; i < r.scene().items.size(); ++i) {
        if (r.scene().items[i].count > 1) {
            (void)r.set_focus(i);
            break;
        }
    }
    expect(r.key(ChartKey::Enter).activated && r.zoom() == 2.0f,
           "Enter expands the focused cluster");
    MapSpec off = s;
    off.options.cluster.enabled = false;
    r.reset_view();
    r.set_spec(off);
    (void)r.update();
    expect(r.click(r.scene().items[0].center).kind != MapClick::Kind::Expand,
           "no cluster, no expand");
}

} // namespace

int main() {
    test_basics();
    test_reveal();
    test_update_and_morph();
    test_drilldown();
    test_camera_and_hover();
    test_arcs_and_beads();
    test_states();
    test_cluster_expand();
    return finish("chart_map_raster");
}
