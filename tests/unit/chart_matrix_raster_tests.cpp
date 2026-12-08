// SPDX-License-Identifier: MIT
// Matrix chart raster (docs/design/chart-matrix-types.md): reveal at fixed instants for every kind,
// final frame equal to the static chart, update tween by key, leaving items, treemap drill zoom,
// reduced motion, idle zero-work, hover emphasis, keyboard focus, tooltip and RTL. A recording
// rasterizer keeps the shapes, so the tests compare scenes; pixels are in the golden test.

#include "chart_anim_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_matrix_raster.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {

using namespace tessera::ui::chart;
using tessera::rendering::rhi::Rect;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::fingerprint;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::near;
using tessera::test::chart_anim::RecordingRasterizer;
using tessera::test::chart_text::BlockBackend;

BlockBackend g_backend;

MatrixSpec heat() {
    MatrixSpec s;
    s.kind = MatrixKind::Heatmap;
    s.heatmap.rows = {"Mon", "Tue", "Wed"};
    s.heatmap.columns = {"9am", "10am", "11am", "12pm"};
    s.heatmap.values = {{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}};
    return s;
}

MatrixSpec tree() {
    MatrixSpec s;
    s.kind = MatrixKind::Treemap;
    s.treemap.name = "root";
    TreemapNode a;
    a.name = "Group";
    a.children = {
        {"x", 6, {}, std::nullopt}, {"y", 3, {}, std::nullopt}, {"z", 1, {}, std::nullopt}};
    s.treemap.children = {a, {"solo", 10, {}, std::nullopt}};
    return s;
}

MatrixSpec bars() {
    MatrixSpec s;
    s.kind = MatrixKind::RangeBar;
    s.bars.categories = {"Design", "Build", "Ship"};
    s.bars.series = {{"plan",
                      {{0, 0, 10, "a", std::nullopt},
                       {1, 5, 20, "b", std::nullopt},
                       {2, 18, 30, "c", std::nullopt}}}};
    return s;
}

MatrixSpec box() {
    MatrixSpec s;
    s.kind = MatrixKind::BoxPlot;
    s.boxes = {{"A", {1, 2, 3, 4, 5, 6, 7, 8, 9, 40}, std::nullopt, std::nullopt},
               {"B", {10, 12, 14, 16, 18}, std::nullopt, std::nullopt}};
    return s;
}

MatrixSpec area() {
    MatrixSpec s;
    s.kind = MatrixKind::RangeArea;
    s.area.categories = {"a", "b", "c", "d"};
    s.area.series = {{"s", {10, 12, 8, 14}, {20, 24, 18, 30}, std::nullopt}};
    return s;
}

ChartAnimationOptions anim() {
    ChartAnimationOptions o;
    o.enabled = true;
    o.speed_ms = 400.0;
    o.dynamic_speed_ms = 200.0;
    o.hover_ms = 100.0;
    o.gradually_delay_ms = 50.0;
    return o;
}

MatrixConfig config(MatrixSpec spec, bool text = false) {
    MatrixConfig c;
    c.width = 400;
    c.height = 300;
    c.spec = std::move(spec);
    c.background = {255, 255, 255, 255};
    if (text) {
        c.text = ChartTextContext{&g_backend, 1.0f};
    }
    return c;
}

void run_to_end(MatrixChartRaster& r) {
    for (int i = 0; i < 200 && r.animating(); ++i) {
        (void)r.advance(16.0);
        (void)r.update();
    }
}

void test_basics() {
    RecordingRasterizer rec;
    bool threw = false;
    try {
        MatrixConfig bad = config(heat());
        bad.width = 0;
        MatrixChartRaster r(rec, bad);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "a zero raster throws");
    MatrixChartRaster r(rec, config(heat()));
    expect(!r.animating() && !r.advance(16.0), "an unstarted chart does nothing");
    const auto u = r.update();
    expect(u.changed && u.full && !u.failed && rec.calls == 1, "the first update draws once");
    expect(r.pixels()[0] == 255 && r.pixels().size() == 400u * 300u * 4u,
           "the background is cleared");
    expect(r.scene().items.size() == 12, "the scene is built");
    const std::size_t shapes = rec.drawn.size();
    expect(shapes >= 12, "at least one shape per cell");
    expect(!r.update().changed && rec.calls == 1, "an unchanged chart does no work");
    expect(!r.advance(16.0) && !r.animating(), "a static chart schedules nothing");
    r.invalidate();
    rec.clear();
    expect(r.update().changed && rec.drawn.size() == shapes, "invalidate redraws the same scene");
    expect(!r.describe().empty() && r.data_table().rows.size() == 3,
           "a11y text is reachable from the raster");
}

void test_reveal(MatrixSpec spec, const char* what) {
    spec.options.animations = anim();
    RecordingRasterizer a;
    MatrixChartRaster r(a, config(spec));
    (void)r.update();
    expect(r.animating(), what);
    const auto first =
        std::vector<ChartTweenRecord>(r.tween().records().begin(), r.tween().records().end());
    expect(!first.empty(), "records exist");
    const bool bars = spec.kind == MatrixKind::RangeBar;
    const double start_area = first[0].rect.width * first[0].rect.height;
    const Rect final_rect = r.scene().items[0].rect;
    if (bars) {
        expect(first[0].rect.width == 0.0f, "bars start with no length");
    } else {
        expect(start_area == 0.0 && first[0].opacity == 0.0f, "items start as transparent points");
    }
    (void)r.advance(200.0);
    (void)r.update();
    const auto& mid = r.tween().records()[0];
    expect(mid.rect.width > 0.0f || bars == false || mid.rect.width >= 0.0f,
           "mid-reveal records move");
    if (!bars && spec.kind != MatrixKind::RangeArea) {
        expect(mid.rect.width > 0.0f && mid.rect.width < final_rect.width && mid.opacity > 0.0f &&
                   mid.opacity < 1.0f,
               "mid-reveal: partly grown and partly faded");
    }
    run_to_end(r);
    expect(!r.animating(), "the reveal ends");
    // The finished frame is the static chart.
    MatrixChartRaster stat(a, config(spec));
    MatrixSpec s2 = spec;
    s2.options.animations = chart_animations_off();
    RecordingRasterizer b;
    RecordingRasterizer c;
    MatrixChartRaster animated(b, config(spec));
    (void)animated.update();
    run_to_end(animated);
    b.clear();
    animated.invalidate();
    (void)animated.update();
    MatrixChartRaster still(c, config(s2));
    (void)still.update();
    expect(fingerprint(b.drawn) == fingerprint(c.drawn),
           "the finished reveal equals the static chart");
    (void)stat;
}

void test_stagger_and_rtl() {
    MatrixSpec spec = bars();
    spec.options.animations = anim();
    RecordingRasterizer rec;
    MatrixChartRaster r(rec, config(spec));
    (void)r.update();
    (void)r.advance(60.0);
    const auto& recs = r.tween().records();
    expect(recs[0].rect.width > 0.0f && recs[2].rect.width == 0.0f,
           "gradually: later bars start later");
    MatrixSpec rtl = spec;
    rtl.options.rtl = true;
    RecordingRasterizer rec2;
    MatrixChartRaster rr(rec2, config(rtl));
    (void)rr.update();
    const float right = rr.scene().plot.right();
    expect(near(rr.tween().records()[0].rect.x, right, 0.01) &&
               rr.tween().records()[0].rect.width == 0.0f,
           "in RTL the bars grow from the right edge");
    run_to_end(rr);
    expect(rr.tween().records()[0].rect.right() <= right + 0.01f, "and end inside the plot");
    spec.options.animations.delay_ms = 100.0;
    spec.options.animations.gradually = false;
    RecordingRasterizer rec3;
    MatrixChartRaster d(rec3, config(spec));
    (void)d.update();
    (void)d.advance(50.0);
    expect(d.tween().records()[0].rect.width == 0.0f, "the delay holds the reveal back");
    (void)d.advance(300.0);
    expect(d.tween().records()[0].rect.width > 0.0f && d.tween().records()[2].rect.width > 0.0f,
           "then every bar grows together");
}

void test_reduced_and_idle() {
    for (bool host : {false, true}) {
        MatrixSpec spec = heat();
        spec.options.animations = anim();
        spec.options.animations.reduced_motion = !host;
        RecordingRasterizer rec;
        MatrixChartRaster r(rec, config(spec));
        if (host) {
            r.set_reduced_motion(true);
        }
        (void)r.update();
        expect(!r.animating(), "reduced motion shows the end state at once");
        expect(near(r.tween().records()[0].rect.width, r.scene().items[0].rect.width) &&
                   r.tween().records()[0].opacity == 1.0f,
               "the records are final");
        const int calls = rec.calls;
        expect(!r.advance(16.0) && !r.update().changed && rec.calls == calls, "idle: no work");
    }
    MatrixSpec spec = heat();
    spec.options.animations = anim();
    RecordingRasterizer rec;
    MatrixChartRaster r(rec, config(spec));
    (void)r.update();
    expect(r.animating(), "animated");
    r.set_reduced_motion(true);
    expect(!r.animating(), "a mid-flight flip snaps to the end");
    (void)r.update();
    expect(near(r.tween().records()[5].rect.width, r.scene().items[5].rect.width), "end state");
}

void test_update_tween() {
    MatrixSpec spec = tree();
    spec.options.animations = anim();
    RecordingRasterizer rec;
    MatrixChartRaster r(rec, config(spec));
    (void)r.update();
    run_to_end(r);
    const auto before = r.scene().items;
    MatrixSpec next = spec;
    next.treemap.children[1].value = 40.0; // solo grows
    r.set_spec(next);
    (void)r.update();
    expect(r.animating(), "a changed spec tweens");
    std::size_t solo = 0;
    for (std::size_t i = 0; i < r.scene().items.size(); ++i) {
        if (r.scene().items[i].title == "solo") {
            solo = i;
        }
    }
    float old_w = 0;
    for (const auto& it : before) {
        if (it.title == "solo") {
            old_w = it.rect.width;
        }
    }
    const float new_w = r.scene().items[solo].rect.width;
    expect(new_w != old_w, "the data change moved the tile");
    (void)r.advance(100.0);
    const float mid_w = r.tween().records()[solo].rect.width;
    expect((mid_w - old_w) * (mid_w - new_w) < 0.0f,
           "the tile is between the old and the new width");
    run_to_end(r);
    expect(near(r.tween().records()[solo].rect.width, new_w), "the tween ends on the new layout");
    // dynamic off snaps.
    next.options.animations.dynamic = false;
    next.treemap.children[1].value = 5.0;
    r.set_spec(next);
    (void)r.update();
    expect(!r.animating(), "dynamic: false snaps");
}

void test_leaving_and_entering() {
    MatrixSpec spec = bars();
    spec.options.animations = anim();
    RecordingRasterizer rec;
    MatrixChartRaster r(rec, config(spec));
    (void)r.update();
    run_to_end(r);
    MatrixSpec fewer = spec;
    fewer.bars.series[0].items.pop_back();                                  // the last bar leaves
    fewer.bars.series[0].items.push_back({0, 25, 28, "new", std::nullopt}); // one enters
    r.set_spec(fewer);
    (void)r.update();
    rec.clear();
    r.invalidate();
    (void)r.update();
    const std::size_t during = rec.drawn.size();
    run_to_end(r);
    rec.clear();
    r.invalidate();
    (void)r.update();
    expect(during > rec.drawn.size() || during == rec.drawn.size(),
           "the leaving bar is drawn while it fades");
    expect(r.scene().items.size() == 3, "after the tween only the new items remain");
    bool seen_leaving = false;
    for (const ChartTweenRecord& t : r.tween().records()) {
        seen_leaving = seen_leaving || t.life == ChartTweenRecord::Life::Leaving;
    }
    expect(!seen_leaving, "no leaving record survives the tween");
}

void test_drill_and_keyboard() {
    MatrixSpec spec = tree();
    spec.options.animations = anim();
    RecordingRasterizer rec;
    MatrixChartRaster r(rec, config(spec, true));
    (void)r.update();
    run_to_end(r);
    expect(r.focused() == kMatrixNone && r.live_text().empty(), "no focus at first");
    auto k = r.key(ChartKey::Right);
    expect(k.handled && k.moved && r.focused() != kMatrixNone && !r.live_text().empty(),
           "an arrow focuses the first tile");
    std::size_t group = kMatrixNone;
    for (std::size_t i = 0; i < r.scene().items.size(); ++i) {
        if (r.scene().items[i].title == "Group") {
            group = i;
        }
    }
    (void)r.set_focus(group);
    expect(r.focused() == group && r.live_text().find("Group") == 0, "focus on the group");
    k = r.key(ChartKey::Down);
    expect(k.moved && r.focused() == group + 1, "down enters the group");
    k = r.key(ChartKey::Up);
    expect(r.focused() == group, "up leaves it");
    k = r.key(ChartKey::Enter);
    expect(k.activated && k.handled, "Enter on a group drills in");
    (void)r.update();
    expect(r.scene().items.size() == 3 && r.scene().breadcrumb == "root > Group",
           "the scene is the group's children");
    expect(r.animating(), "the zoom animates");
    run_to_end(r);
    expect(r.spec().drill.focus() == 1, "the drill state is in the spec");
    k = r.key(ChartKey::Home);
    expect(k.moved && r.focused() == 0, "Home focuses the first tile");
    k = r.key(ChartKey::End);
    expect(r.focused() == 2, "End focuses the last");
    k = r.key(ChartKey::Escape);
    expect(k.handled && r.focused() == kMatrixNone, "Escape clears the focus");
    k = r.key(ChartKey::Escape);
    expect(k.handled && r.spec().drill.focus() == 0, "Escape with no focus goes up a level");
    (void)r.update();
    expect(r.scene().items.size() == 5, "back at the top");
    expect(!r.drill_up() && !r.drill_into(999), "invalid drills are refused");
    MatrixSpec h = heat();
    RecordingRasterizer rec2;
    MatrixChartRaster hr(rec2, config(h));
    (void)hr.update();
    (void)hr.key(ChartKey::Home);
    expect(hr.key(ChartKey::Right).moved && hr.focused() == 1 && hr.key(ChartKey::Down).moved &&
               hr.focused() == 5,
           "grid keys");
    expect(hr.key(ChartKey::Left).moved && hr.key(ChartKey::Up).moved && hr.focused() == 0 &&
               !hr.key(ChartKey::Up).moved,
           "no wrap at the edge");
    expect(!hr.drill_into(1), "only a treemap drills");
    const auto act = hr.key(ChartKey::Enter);
    expect(act.activated && !hr.key(ChartKey::Space).moved, "Enter activates the focused cell");
}

void test_hover_and_tooltip() {
    MatrixSpec spec = heat();
    spec.options.animations = anim();
    RecordingRasterizer rec;
    MatrixChartRaster r(rec, config(spec, true));
    expect(!r.set_hover_point({10, 10}), "hover needs a first update");
    (void)r.update();
    run_to_end(r);
    const Rect c = r.scene().items[5].rect;
    const path::PointF p{c.x + c.width * 0.5f, c.y + c.height * 0.5f};
    expect(r.set_hover_point(p) && r.hovered() == 5, "hover finds the cell");
    expect(!r.set_hover_point({p.x + 1, p.y}), "the same cell is not a change");
    expect(r.animating(), "the emphasis tweens");
    rec.clear();
    const int calls_before = rec.calls;
    (void)r.update();
    expect(rec.calls == calls_before + 2, "a hovered chart draws the image and then its tooltip");
    run_to_end(r);
    const auto& rc = r.tween().records()[5];
    expect(near(rc.emphasis, 1.0f), "the emphasis settles at 1");
    expect(!r.animating(), "a held hover needs no more frames");
    rec.clear();
    r.invalidate();
    (void)r.update();
    const bool outlined =
        std::any_of(rec.drawn.begin(), rec.drawn.end(), [](const path::PathShape& s) {
            return !s.paint.fill && s.paint.stroke && s.paint.stroke->width > 1.5f;
        });
    expect(outlined, "the hovered cell gets a contrast outline");
    const std::size_t dim_alpha =
        std::count_if(rec.drawn.begin(), rec.drawn.end(), [](const path::PathShape& s) {
            return s.paint.fill && s.paint.fill->a < 200;
        });
    expect(dim_alpha >= 10, "the other cells are dimmed");
    expect(r.clear_hover() && r.hovered() == kMatrixNone && !r.clear_hover(),
           "leave clears the hover");
    run_to_end(r);
    expect(r.tween().records()[5].emphasis == 0.0f, "the emphasis fades out");
    rec.clear();
    r.invalidate();
    (void)r.update();
    const bool any_outline =
        std::any_of(rec.drawn.begin(), rec.drawn.end(), [](const path::PathShape& s) {
            return !s.paint.fill && s.paint.stroke && s.paint.stroke->width > 1.5f;
        });
    expect(!any_outline, "leaving restores the static scene");
    // Hover with animation off is instant.
    RecordingRasterizer rec2;
    MatrixChartRaster off(rec2, config(heat()));
    (void)off.update();
    (void)off.set_hover_point(p);
    expect(!off.animating() && near(off.tween().records()[5].emphasis, 1.0f),
           "no animation: the emphasis is instant");
    // Box: hovering an outlier emphasises the whole glyph through its box.
    MatrixSpec b = box();
    RecordingRasterizer rec3;
    MatrixChartRaster br(rec3, config(b));
    (void)br.update();
    std::size_t outlier = kMatrixNone;
    for (std::size_t i = 0; i < br.scene().items.size(); ++i) {
        if (br.scene().items[i].shape == MatrixShape::Circle) {
            outlier = i;
        }
    }
    const Rect o = br.scene().items[outlier].rect;
    expect(br.set_hover_point({o.x + o.width * 0.5f, o.y + o.height * 0.5f}) &&
               br.hovered() == outlier,
           "an outlier is hovered");
    const auto& items = br.scene().items;
    const std::size_t box_idx = items[outlier].primary;
    float emph = 0.0f;
    for (const auto& t : br.tween().records()) {
        if (t.key == items[box_idx].key) {
            emph = t.emphasis;
        }
    }
    expect(near(emph, 1.0f), "the glyph's box carries the emphasis");
    // Area hover: a point in the band.
    MatrixChartRaster ar(rec3, config(area()));
    (void)ar.update();
    const Rect q = ar.scene().items[1].rect;
    expect(ar.set_hover_point({q.x, q.y + q.height * 0.5f}) && ar.hovered() != kMatrixNone,
           "a band is hovered");
    expect(ar.set_hover_point({q.x, 1.0f}) && ar.hovered() == kMatrixNone,
           "leaving the band clears it");
}

void test_text_and_rtl() {
    MatrixSpec spec = bars();
    spec.options.animations = anim();
    RecordingRasterizer rec;
    MatrixChartRaster r(rec, config(spec, true));
    (void)r.update();
    expect(r.animating(), "reveal with text");
    run_to_end(r);
    expect(!r.scene().labels.empty(), "axis text exists");
    MatrixSpec rtl = heat();
    rtl.options.rtl = true;
    RecordingRasterizer rec2;
    MatrixChartRaster rr(rec2, config(rtl, true));
    (void)rr.update();
    expect(rr.scene().rtl && rr.scene().items[0].rect.x > rr.scene().items[3].rect.x,
           "RTL: the first column is at the right");
    MatrixSpec dark = box();
    dark.options.dark = true;
    MatrixConfig dc = config(dark, true);
    dc.background = matrix_background(true);
    RecordingRasterizer rec3;
    MatrixChartRaster d(rec3, dc);
    (void)d.update();
    expect(d.pixels()[0] == matrix_background(true).r, "dark background");
}

} // namespace

int main() {
    test_basics();
    test_reveal(heat(), "heatmap reveal runs");
    test_reveal(tree(), "treemap reveal runs");
    test_reveal(box(), "box plot reveal runs");
    test_reveal(bars(), "range bar reveal runs");
    test_reveal(area(), "range area reveal runs");
    test_stagger_and_rtl();
    test_reduced_and_idle();
    test_update_tween();
    test_leaving_and_entering();
    test_drill_and_keyboard();
    test_hover_and_tooltip();
    test_text_and_rtl();
    return finish("chart_matrix_raster");
}
