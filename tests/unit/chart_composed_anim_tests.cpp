// SPDX-License-Identifier: MIT
// Animation of composed (mixed) options charts (docs/design/chart-axes-composition.md section 4):
// the initial reveal of columns, lines and areas at fixed instants, the update tween with the axis
// rescale, hover emphasis of columns and line points, reduced motion and the idle chart. Explicit
// dt everywhere, no wall clock; shapes are compared through a recording rasterizer.

#include "chart_composed_support.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::composed;
using tessera::test::chart_anim::fingerprint;
using tessera::test::chart_anim::linear_animations;
using tessera::test::chart_anim::RecordingRasterizer;

constexpr std::uint32_t kW = 400;
constexpr std::uint32_t kH = 300;

OptionsChartConfig config(ChartSpec spec, bool text = false, bool animated = true) {
    OptionsChartConfig c;
    c.width = kW;
    c.height = kH;
    spec.options.animations = animated ? linear_animations() : chart_animations_off();
    c.spec = std::move(spec);
    if (text) {
        c.text = text_context();
    }
    return c;
}

std::vector<float> drawn_after(OptionsChartRaster& raster, RecordingRasterizer& rec) {
    rec.clear();
    (void)raster.update();
    return fingerprint(rec.drawn);
}

std::vector<float> static_final(const ChartSpec& spec) {
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config(spec, false, false));
    return drawn_after(raster, rec);
}

const ChartTweenRecord* find(std::span<const ChartTweenRecord> records, std::size_t key) {
    for (const ChartTweenRecord& r : records) {
        if (r.key == key) {
            return &r;
        }
    }
    return nullptr;
}

void reveal() {
    const ChartSpec spec = combo();
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config(spec));
    const std::vector<float> first = drawn_after(raster, rec);
    expect(raster.animating() && raster.tween().records().size() == 12,
           "the first update starts a reveal over every column and every line and area point");
    const OptionsChartScene& sc = raster.scene();
    const ChartTweenRecord* bar = find(raster.tween().records(), options_chart_key(0, 1));
    const ChartTweenRecord* line = find(raster.tween().records(), options_chart_key(1, 1));
    const ChartTweenRecord* area = find(raster.tween().records(), options_chart_key(2, 3));
    expect(bar && line && area, "records for a column, a line point and an area point");
    expect(near(bar->rect.height, 0.0, 1e-3) && near(bar->rect.y, sc.baseline, 1e-3) &&
               near(line->y, sc.baseline, 1e-3) && near(area->y, sc.baseline, 1e-3) &&
               line->radius == 0.0f,
           "at t = 0 everything is flat on the baseline");
    const ChartBarRect& fb = sc.bars[1];
    const float fl = sc.line_points[1][1].y;
    const float fa = sc.line_points[2][3].y;
    (void)raster.advance(500.0);
    bar = find(raster.tween().records(), options_chart_key(0, 1));
    line = find(raster.tween().records(), options_chart_key(1, 1));
    area = find(raster.tween().records(), options_chart_key(2, 3));
    expect(near(bar->rect.height, fb.rect.height * 0.5f, 1e-2) &&
               near(bar->rect.bottom(), fb.rect.bottom(), 1e-2),
           "a column is half grown at half time, still anchored on the baseline");
    expect(near(line->y, (sc.baseline + fl) * 0.5f, 1e-2) &&
               near(area->y, (sc.baseline + fa) * 0.5f, 1e-2),
           "line and area points are half way up at half time");
    const std::vector<float> mid = drawn_after(raster, rec);
    expect(mid != first, "the frame changes while revealing");
    expect(raster.advance(100.0) && drawn_after(raster, rec) != mid, "and again a little later");
    (void)raster.advance(1000.0);
    expect(!raster.animating(), "the reveal ends");
    expect(drawn_after(raster, rec) == static_final(spec),
           "the last frame is bit-identical to a chart that never animated");
    expect(first != static_final(spec), "the first frame is the collapsed one");
}

void reveal_each_kind() {
    ChartSpec area;
    area.type = ChartType::Area;
    area.options.yaxis.reversed = true; // composed
    area.series = {series("a", {1, 4, 2, 5}), series("b", {2, 1, 3, 2})};
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config(area));
    (void)raster.update();
    expect(raster.tween().records().size() == 8 && raster.animating(), "an area chart reveals too");
    (void)raster.advance(2000.0);
    expect(drawn_after(raster, rec) == static_final(area),
           "the area chart ends on the static frame");

    ChartSpec stacked = area;
    stacked.options.area_stacked = true;
    RecordingRasterizer rec2;
    OptionsChartRaster r2(rec2, config(stacked));
    (void)r2.update();
    (void)r2.advance(400.0);
    const std::vector<float> mid = drawn_after(r2, rec2);
    (void)r2.advance(2000.0);
    const std::vector<float> done = drawn_after(r2, rec2);
    expect(mid != done && done == static_final(stacked),
           "stacked areas reveal and end on the static frame");

    ChartSpec log = plain_line({10, 100, 1000});
    log.options.yaxis.scale = ChartAxisScale::Log;
    RecordingRasterizer rec3;
    OptionsChartRaster r3(rec3, config(log));
    (void)r3.update();
    expect(r3.animating(), "a log chart reveals");
    (void)r3.advance(5000.0);
    expect(drawn_after(r3, rec3) == static_final(log), "and ends on the static frame");
}

// The spec with the animation record of config() (set_spec replaces it with the record it is
// given).
ChartSpec animated(ChartSpec s) {
    s.options.animations = linear_animations();
    return s;
}

ChartSpec doubled(ChartSpec s) {
    s.options.animations = linear_animations();
    for (double& v : s.series[0].data) {
        v *= 3.0;
    }
    for (double& v : s.series[2].data) {
        v *= 3.0;
    }
    return s;
}

std::vector<float> grid0(const RecordingRasterizer& rec) {
    return rec.drawn.empty() ? std::vector<float>{}
                             : fingerprint(std::vector<path::PathShape>{rec.drawn.front()});
}

void rescale() {
    const ChartSpec before = combo();
    const ChartSpec after = doubled(before);
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config(before));
    (void)raster.update();
    (void)raster.advance(5000.0);
    (void)drawn_after(raster, rec);
    const std::vector<float> old_grid = grid0(rec);
    const double old_max = raster.scene().axes[0].max;
    expect(!raster.animating() && !old_grid.empty(), "the reveal is over");

    expect(raster.set_spec(after) && !raster.animating(),
           "set_spec alone starts nothing until update");
    (void)drawn_after(raster, rec);
    expect(raster.animating() && raster.scene().axes[0].max > old_max,
           "an update with a larger domain starts the rescale tween");
    (void)raster.advance(0.0);
    const std::vector<float> start_grid = grid0(rec);
    RecordingRasterizer fresh_rec;
    OptionsChartRaster fresh(fresh_rec, config(after, false, false));
    (void)fresh.update();
    const std::vector<float> new_grid = grid0(fresh_rec);
    expect(new_grid != old_grid && start_grid != new_grid,
           "at t = 0 the new ticks are drawn over the old domain");
    (void)raster.advance(250.0);
    (void)drawn_after(raster, rec);
    const std::vector<float> mid_grid = grid0(rec);
    expect(mid_grid != old_grid && mid_grid != new_grid,
           "half way the gridlines are between the old and the new");
    const ChartTweenRecord* bar = find(raster.tween().records(), options_chart_key(0, 3));
    expect(bar != nullptr && bar->rect.height > 0.0f, "the columns tween to their new heights");
    (void)raster.advance(1000.0);
    expect(!raster.animating(), "the rescale ends");
    expect(drawn_after(raster, rec) == static_final(after),
           "the last frame equals the static chart of the new data");
    expect(grid0(rec) == new_grid, "with the new gridlines");

    expect(raster.set_spec(animated(before)), "the data can come back");
    (void)raster.update();
    (void)raster.advance(100.0);
    expect(raster.set_spec(after), "an update mid-flight is accepted");
    (void)raster.update();
    (void)raster.advance(5000.0);
    expect(drawn_after(raster, rec) == static_final(after),
           "an interrupted rescale still ends on the final frame");

    ChartSpec snap = combo();
    snap.options.animations = linear_animations();
    snap.options.animations.dynamic = false;
    snap.options.animations.speed_ms = 0.0;
    RecordingRasterizer rs;
    OptionsChartConfig c;
    c.width = kW;
    c.height = kH;
    c.spec = snap;
    OptionsChartRaster snapper(rs, c);
    (void)snapper.update();
    expect(!snapper.animating(), "a zero-length reveal does not run");
    ChartSpec next = doubled(snap);
    next.options.animations = snap.options.animations;
    expect(snapper.set_spec(next), "new data");
    (void)snapper.update();
    expect(!snapper.animating(), "dynamic false snaps the update and the axes");
}

void rescale_text() {
    const ChartSpec before = combo();
    const ChartSpec after = doubled(before);
    RecordingRasterizer rec;
    OptionsChartConfig cfg = config(before, true);
    OptionsChartRaster raster(rec, cfg);
    (void)raster.update();
    (void)raster.advance(5000.0);
    (void)raster.update();
    const std::vector<std::uint8_t> old_pixels(raster.pixels().begin(), raster.pixels().end());
    expect(raster.set_spec(after), "new data");
    (void)raster.update();
    (void)raster.advance(250.0);
    (void)raster.update();
    const std::vector<std::uint8_t> mid(raster.pixels().begin(), raster.pixels().end());
    (void)raster.advance(5000.0);
    (void)raster.update();
    const std::vector<std::uint8_t> end(raster.pixels().begin(), raster.pixels().end());
    RecordingRasterizer rec2;
    OptionsChartRaster fresh(rec2, config(after, true, false));
    (void)fresh.update();
    expect(std::equal(end.begin(), end.end(), fresh.pixels().begin(), fresh.pixels().end()),
           "the settled text equals the text of a chart that never animated");
    expect(mid != end && mid != old_pixels, "tick labels move while the axis rescales");
}

void reduced_motion() {
    const ChartSpec spec = combo();
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config(spec));
    raster.set_reduced_motion(true);
    const std::vector<float> at_once = drawn_after(raster, rec);
    expect(!raster.animating() && at_once == static_final(spec),
           "reduced motion draws the end state at once");
    RecordingRasterizer rec2;
    OptionsChartRaster r2(rec2, config(spec));
    (void)r2.update();
    (void)r2.advance(300.0);
    expect(r2.animating(), "mid-flight");
    r2.set_reduced_motion(true);
    expect(!r2.animating() && drawn_after(r2, rec2) == static_final(spec),
           "reduced motion mid-flight jumps to the end");
    expect(r2.set_spec(doubled(spec)), "new data");
    (void)r2.update();
    expect(!r2.animating(), "and later updates and rescales snap");
    ChartSpec off = spec;
    RecordingRasterizer rec3;
    OptionsChartRaster r3(rec3, config(off, false, false));
    (void)r3.update();
    ChartSpec off_next = doubled(off);
    off_next.options.animations = chart_animations_off();
    expect(!r3.animating() && r3.set_spec(off_next), "animations off draw static");
    (void)r3.update();
    expect(!r3.animating(), "and update static");
}

void idle() {
    const ChartSpec spec = combo();
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config(spec));
    (void)raster.update();
    (void)raster.advance(5000.0);
    (void)raster.update();
    const int calls = rec.calls;
    expect(!raster.advance(16.0) && !raster.update().changed && rec.calls == calls,
           "a settled chart does no work and draws nothing");
    expect(!raster.animating(), "and needs no wake");
}

void hover() {
    const ChartSpec spec = combo();
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config(spec));
    (void)raster.update();
    (void)raster.advance(5000.0);
    const std::vector<float> settled = drawn_after(raster, rec);
    const OptionsChartScene& sc = raster.scene();
    const ChartBarRect& bar = sc.bars[2];
    const path::PointF on_bar{bar.rect.x + bar.rect.width * 0.5f, bar.rect.bottom() - 3.0f};
    expect(raster.set_hover_point(on_bar) && raster.hovered_key() == options_chart_key(0, 2),
           "a column under the pointer is hovered");
    expect(raster.animating(), "the emphasis runs");
    (void)raster.advance(200.0);
    const ChartTweenRecord* r = find(raster.tween().records(), options_chart_key(0, 2));
    expect(r != nullptr && r->emphasis == 1.0f, "the emphasis reaches 1");
    const std::vector<float> hovered = drawn_after(raster, rec);
    expect(hovered != settled && !raster.animating(),
           "a held hover is drawn though the tween is idle");
    expect(!raster.set_hover_point(on_bar), "the same item is not a change");

    const path::PointF on_point = sc.line_points[1][1];
    expect(raster.set_hover_point(on_point) && raster.hovered_key() == options_chart_key(1, 1),
           "a line point near the pointer is hovered");
    (void)raster.advance(200.0);
    const std::vector<float> point_hover = drawn_after(raster, rec);
    expect(point_hover != hovered && point_hover != settled, "the point grows a marker");
    r = find(raster.tween().records(), options_chart_key(1, 1));
    expect(r != nullptr && r->emphasis == 1.0f, "the line point's emphasis reaches 1");

    expect(raster.clear_hover(), "leaving clears the hover");
    (void)raster.advance(500.0);
    expect(drawn_after(raster, rec) == settled, "leaving restores the static scene bit for bit");
    expect(!raster.set_hover_point({1.0f, 1.0f}) && !raster.hovered_key(), "a miss hovers nothing");
}

} // namespace

int main() {
    reveal();
    reveal_each_kind();
    rescale();
    rescale_text();
    reduced_motion();
    idle();
    hover();
    return finish("chart_composed_anim");
}
