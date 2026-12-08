// SPDX-License-Identifier: MIT
// Composed (mixed) options charts (docs/design/chart-axes-composition.md sections 1 to 3): which
// specs are composed, validation, the scene of columns, lines and areas on shared and separate
// scales, logarithmic, reversed and opposite axes, tick placement, stacked variants, per-point
// colours, the monochrome theme, axis text and the description. Pure geometry through
// build_options_chart_scene; animation is chart_composed_anim, interaction chart_composed_interact.

#include "chart_composed_support.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::composed;
using tessera::rendering::rhi::Rect;

// A scene that lacks what the checks below index would crash them: report it and stop the section.
#define NEED(cond)                                                                                 \
    if (!(cond)) {                                                                                 \
        expect(false, "need: " #cond);                                                             \
        return;                                                                                    \
    }

void vocabulary() {
    ChartSpec plain;
    plain.type = ChartType::Bar;
    plain.series = {series("a", {1, 2})};
    expect(!chart_is_composed(plain), "a plain spec is not composed");
    expect(!scene_of(plain).composed, "a plain spec keeps the original scene builder");

    const auto composed = [&](auto edit) {
        ChartSpec s = plain;
        edit(s);
        return chart_is_composed(s);
    };
    expect(composed([](ChartSpec& s) { s.series[0].type = ChartType::Line; }),
           "a different series type composes");
    expect(!composed([](ChartSpec& s) { s.series[0].type = ChartType::Bar; }),
           "the same series type does not");
    expect(composed([](ChartSpec& s) { s.series[0].y_axis = 1; }), "a y axis index composes");
    expect(composed([](ChartSpec& s) { s.options.extra_yaxes.resize(1); }),
           "an extra axis composes");
    expect(composed([](ChartSpec& s) { s.options.yaxis.scale = ChartAxisScale::Log; }),
           "a log axis composes");
    expect(composed([](ChartSpec& s) { s.options.yaxis.reversed = true; }),
           "a reversed axis composes");
    expect(composed([](ChartSpec& s) { s.options.yaxis.opposite = true; }),
           "an opposite axis composes");
    expect(composed([](ChartSpec& s) { s.options.xaxis.reversed = true; }),
           "a reversed x axis composes");
    expect(composed([](ChartSpec& s) { s.options.xaxis.opposite = true; }),
           "an opposite x axis composes");
    expect(composed([](ChartSpec& s) { s.options.xaxis.tick_placement = ChartTickPlacement::On; }),
           "tick placement On composes");
    expect(composed([](ChartSpec& s) { s.series[0].point_colors = {{1, 2, 3, 255}}; }),
           "point colours compose");
    expect(composed([](ChartSpec& s) { s.options.bar.distributed = true; }),
           "distributed colours compose");
    expect(composed([](ChartSpec& s) { s.options.fill.opacities = {0.5f}; }),
           "fill opacities compose");
    expect(composed([](ChartSpec& s) { s.options.area_stacked = true; }), "stacked areas compose");
    expect(!composed([](ChartSpec& s) { s.options.yaxis.crosshair.enabled = true; }),
           "an axis crosshair alone does not");
    ChartSpec scatter = plain;
    scatter.type = ChartType::Scatter;
    scatter.options.yaxis.scale = ChartAxisScale::Log;
    expect(!chart_is_composed(scatter), "a scatter chart is never composed");

    const ChartSpec c = combo();
    expect(chart_series_kind(c, 0) == ChartSeriesKind::Bar &&
               chart_series_kind(c, 1) == ChartSeriesKind::Line &&
               chart_series_kind(c, 2) == ChartSeriesKind::Area,
           "a series is drawn as its own type, else the spec's");
    ChartSpec line_spec = plain_line({1, 2});
    expect(chart_series_kind(line_spec, 0) == ChartSeriesKind::Line &&
               chart_has_kind(c, ChartSeriesKind::Area) &&
               !chart_has_kind(line_spec, ChartSeriesKind::Bar),
           "kinds fall back to the spec type");
    expect(chart_axis_count(c) == 2 && chart_series_axis(c, 1) == 1 && chart_series_axis(c, 0) == 0,
           "the axes and the axis of a series");
    ChartSpec bad = c;
    bad.series[1].y_axis = 7;
    expect(chart_series_axis(bad, 1) == 0, "an axis index out of range falls back to axis 0");
    expect(&chart_y_axis_options(c, 1) == &c.options.extra_yaxes[0] &&
               &chart_y_axis_options(c, 0) == &c.options.yaxis,
           "axis options by index");
}

void validation() {
    using Sev = ChartDiagnosticSeverity;
    ChartSpec s = combo();
    expect(!has_chart_errors(validate_chart_options(s)), "the mixed spec is valid");
    s.series[0].type = ChartType::Scatter;
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_SERIES_TYPE", Sev::Error),
           "a scatter series type is an error");
    s = combo();
    s.series[1].y_axis = 2;
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_Y_AXIS_INDEX", Sev::Error),
           "a missing axis is an error");
    s = combo();
    s.options.yaxis.scale = ChartAxisScale::Log;
    s.options.yaxis.log_base = 1.0;
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_AXIS_LOG", Sev::Error),
           "a log base of 1 is an error");
    s.options.yaxis.log_base = 10.0;
    s.options.yaxis.min = 0.0;
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_AXIS_LOG", Sev::Error),
           "a forced log bound of 0 is an error");
    s = combo();
    s.options.yaxis.scale = ChartAxisScale::Log;
    s.series[0].data[1] = 0.0;
    const auto d = validate_chart_options(s);
    expect(has_diagnostic(d, "TESSERA_CHART_LOG_NON_POSITIVE", Sev::Warning) &&
               !has_chart_errors(d),
           "a zero on a log axis is a warning");
    s = combo();
    s.options.extra_yaxes[0].min = 5.0;
    s.options.extra_yaxes[0].max = 1.0;
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_AXIS_RANGE", Sev::Error),
           "an inverted extra axis range is an error");
    s = combo();
    s.options.extra_yaxes[0].tick_amount = 1;
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_TICK_AMOUNT", Sev::Error),
           "an extra axis tick amount is checked");
    s = combo();
    s.options.theme.monochrome.enabled = true;
    s.options.theme.monochrome.steps = 1;
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_MONOCHROME", Sev::Error),
           "monochrome steps are checked");
    s = combo();
    s.options.fill.opacities = {0.5f, 2.0f};
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_FILL", Sev::Error),
           "fill opacities are checked");
    s = combo();
    s.series[0].point_colors.assign(9, {1, 2, 3, 255});
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_POINT_COLORS", Sev::Warning),
           "extra point colours warn");
    s = combo();
    s.options.xaxis.tick_placement = ChartTickPlacement::On;
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_AXIS_IGNORED", Sev::Warning),
           "tick placement On with bars warns");
    s = combo();
    s.options.bar.stacked = true;
    s.options.bar.stack_type = ChartStackType::Full;
    s.options.yaxis.scale = ChartAxisScale::Log;
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_AXIS_IGNORED", Sev::Warning),
           "a log axis under a 100% stack warns");
    s = combo();
    s.type = ChartType::Line; // bar options on a line spec that has a bar series are used
    s.series[0].type = ChartType::Bar;
    s.options.bar.stacked = true;
    expect(!has_diagnostic(validate_chart_options(s), "TESSERA_CHART_BAR_ON_NON_BAR", Sev::Warning),
           "bar options are not ignored when a series is a column");
    s = combo();
    s.type = ChartType::Pie;
    s.options.yaxis.reversed = true;
    s.series = {series("p", {1, 2})};
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_AXIS_IGNORED", Sev::Warning),
           "axis options on a pie warn");
    s = combo();
    s.options.bar.horizontal = true;
    s.series = {series("a", {1, 2}), series("b", {3, 4})};
    s.options.yaxis.opposite = true;
    expect(has_diagnostic(validate_chart_options(s), "TESSERA_CHART_AXIS_IGNORED", Sev::Warning),
           "opposite under horizontal bars warns");
}

void mixed_scene() {
    const ChartSpec spec = combo();
    const OptionsChartScene sc = scene_of(spec);
    expect(sc.composed && sc.axes.size() == 2 && sc.series_kind.size() == 3,
           "the scene is composed with two axes");
    expect(sc.bars.size() == 4 && sc.line_points.size() == 3 && sc.line_points[0].empty() &&
               sc.line_points[1].size() == 4 && sc.line_points[2].size() == 4,
           "bars only for the column series, a point per category for the others");
    expect(sc.marks.size() == 8 && sc.mark_series.size() == 8,
           "the line and area points are hover targets");
    expect(sc.axes[0].min == 0.0 && sc.axes[0].max >= 180.0,
           "axis 0 holds the columns and the area, from zero");
    expect(sc.axes[1].min > 0.0 && sc.axes[1].max >= 22.0 && sc.axes[1].max < 40.0,
           "axis 1 is its own scale over the margin only");
    bool on_axis1 = true;
    for (std::size_t c = 0; c < 4; ++c) {
        on_axis1 =
            on_axis1 && near(sc.line_points[1][c].y, y_of(sc, 1, spec.series[1].data[c]), 1e-3);
    }
    expect(on_axis1, "the margin line is placed by axis 1");
    bool on_axis0 = true;
    for (std::size_t c = 0; c < 4; ++c) {
        on_axis0 = on_axis0 &&
                   near(sc.line_points[2][c].y, y_of(sc, 0, spec.series[2].data[c]), 1e-3) &&
                   near(sc.bars[c].rect.y, y_of(sc, 0, spec.series[0].data[c]), 1e-3) &&
                   near(sc.bars[c].rect.bottom(), y_of(sc, 0, 0.0), 1e-3);
    }
    expect(on_axis0, "the area and the columns are placed by axis 0");
    expect(sc.static_shapes > 0 && sc.static_shapes < sc.shapes.size() &&
               sc.value_max == sc.axes[0].max && sc.value_ticks == sc.axes[0].ticks,
           "axis 0 mirrors into the original scene fields");
    expect(near(sc.line_points[1][0].x, sc.plot.x + sc.plot.width * 0.125f, 1e-3) &&
               near(sc.bars[0].rect.x + sc.bars[0].rect.width * 0.5f, sc.line_points[1][0].x, 1e-3),
           "a line point sits over the middle of its column");
    expect(scene_of(spec).shapes.size() == sc.shapes.size(), "the scene is deterministic");

    ChartSpec two_bars = combo();
    two_bars.series[1].type = ChartType::Bar;
    const OptionsChartScene tb = scene_of(two_bars);
    expect(tb.bars.size() == 8, "two column series on separate axes");
    expect(tb.bars[0].series == 0 && tb.bars[1].series == 1 &&
               tb.bars[0].rect.right() <= tb.bars[1].rect.x + 1e-3f,
           "grouped columns sit side by side");
    expect(near(tb.bars[1].rect.y, y_of(tb, 1, 12.0), 1e-3),
           "each column group reads its own axis");

    ChartSpec empty = combo();
    empty.series.clear();
    expect(scene_of(empty).shapes.empty(), "a spec with errors draws nothing");
}

void log_axis_scene() {
    ChartSpec s = plain_line({10, 100, 1000, 10000});
    s.options.yaxis.scale = ChartAxisScale::Log;
    const OptionsChartScene sc = scene_of(s);
    const auto& p = sc.line_points[0];
    expect(sc.composed && sc.axes[0].scale == ChartAxisScale::Log && sc.axes[0].min == 10.0 &&
               sc.axes[0].max == 10000.0,
           "a log axis rounds out to powers of ten");
    expect(near(p[0].y - p[1].y, p[1].y - p[2].y, 0.01) &&
               near(p[1].y - p[2].y, p[2].y - p[3].y, 0.01) && p[0].y > p[3].y,
           "equal ratios are equally far apart");
    ChartSpec zero = plain_line({10, 0, 1000, -5});
    zero.options.yaxis.scale = ChartAxisScale::Log;
    const OptionsChartScene zs = scene_of(zero);
    expect(std::isfinite(zs.line_points[0][0].y) && std::isnan(zs.line_points[0][1].y) &&
               std::isnan(zs.line_points[0][3].y),
           "a value at or below zero is a gap on a log axis");

    ChartSpec bars;
    bars.type = ChartType::Bar;
    bars.series = {series("b", {10, 100, 1000})};
    bars.options.yaxis.scale = ChartAxisScale::Log;
    bars.options.yaxis.min = 1.0;
    const OptionsChartScene bs = scene_of(bars);
    expect(bs.bars.size() == 3 && near(bs.bars[0].rect.bottom(), bs.plot.bottom(), 1e-3) &&
               near(bs.bars[0].rect.height, bs.plot.height / 3.0f, 0.05f) &&
               near(bs.bars[1].rect.height, bs.plot.height * 2.0f / 3.0f, 0.05f) &&
               near(bs.bars[2].rect.height, bs.plot.height, 0.05f),
           "log columns grow from the axis minimum, a decade at a time");
}

void reversed_and_placement() {
    ChartSpec s = plain_line({10, 20, 30, 40, 50, 60});
    const float up = scene_of(s).line_points[0][5].y;
    s.options.yaxis.reversed = true;
    const OptionsChartScene r = scene_of(s);
    expect(chart_is_composed(s) && r.line_points[0][5].y > r.line_points[0][0].y &&
               up < scene_of(plain_line({10, 20, 30, 40, 50, 60})).line_points[0][0].y,
           "a reversed axis puts larger values lower");
    ChartSpec bars;
    bars.type = ChartType::Bar;
    bars.series = {series("b", {10, 20, 30})};
    bars.options.yaxis.reversed = true;
    const OptionsChartScene rb = scene_of(bars);
    expect(near(rb.bars[0].rect.y, rb.plot.y, 1e-3) &&
               rb.bars[2].rect.height > rb.bars[0].rect.height,
           "reversed columns hang from the top");

    ChartSpec x = plain_line({1, 2, 3, 4});
    x.options.xaxis.reversed = true;
    const OptionsChartScene xs = scene_of(x);
    expect(xs.line_points[0][0].x > xs.line_points[0][3].x &&
               xs.category_frac[0] > xs.category_frac[3],
           "a reversed x axis runs right to left");
    ChartSpec on = plain_line({1, 2, 3, 4});
    on.options.xaxis.tick_placement = ChartTickPlacement::On;
    const OptionsChartScene os = scene_of(on);
    expect(near(os.line_points[0][0].x, os.plot.x, 1e-3) &&
               near(os.line_points[0][3].x, os.plot.right(), 1e-3),
           "tick placement On spans the plot edge to edge");
    ChartSpec between = plain_line({1, 2, 3, 4});
    between.options.xaxis.reversed = true;
    between.options.xaxis.tick_placement = ChartTickPlacement::Between;
    expect(near(scene_of(between).line_points[0][3].x,
                scene_of(between).plot.x + scene_of(between).plot.width * 0.125f, 1e-3),
           "Between keeps the band centres");
    ChartSpec with_bars = combo();
    with_bars.options.xaxis.tick_placement = ChartTickPlacement::On;
    const OptionsChartScene wb = scene_of(with_bars);
    expect(near(wb.line_points[1][0].x, wb.plot.x + wb.plot.width * 0.125f, 1e-3),
           "with columns the bands stay (On is ignored)");

    ChartSpec h;
    h.type = ChartType::Bar;
    h.options.bar.horizontal = true;
    h.series = {series("b", {10, 20, 30})};
    h.options.yaxis.scale = ChartAxisScale::Log;
    h.options.yaxis.min = 1.0;
    const OptionsChartScene hs = scene_of(h);
    expect(hs.composed && hs.horizontal && hs.bars.size() == 3 &&
               near(hs.bars[0].rect.x, hs.plot.x, 1e-3) &&
               hs.bars[2].rect.width > hs.bars[0].rect.width,
           "horizontal bars use the value axis along x, log included");
}

void stacked_variants() {
    ChartSpec s;
    s.type = ChartType::Bar;
    s.options.bar.stacked = true;
    s.options.yaxis.reversed = false;
    s.options.xaxis.categories = {"a", "b", "c"};
    s.series = {series("x", {10, 20, 30}), series("y", {5, 5, 5}),
                series("l", {1, 2, 3}, ChartType::Line)};
    const OptionsChartScene sc = scene_of(s);
    NEED(sc.bars.size() == 6);
    expect(sc.composed && sc.bars.size() == 6, "stacked columns with a line");
    expect(near(sc.bars[1].rect.bottom(), sc.bars[0].rect.y, 1e-3) && sc.bars[1].from == 10.0 &&
               sc.bars[1].to == 15.0,
           "the second segment sits on the first");
    ChartSpec full = s;
    full.options.bar.stack_type = ChartStackType::Full;
    full.series.pop_back();
    full.options.bar.distributed = true; // keeps it composed
    full.options.theme.monochrome.enabled = false;
    const OptionsChartScene fs = scene_of(full);
    NEED(fs.bars.size() >= 2);
    expect(fs.axes[0].min == 0.0 && fs.axes[0].max == 1.0 &&
               near(fs.bars[0].rect.height + fs.bars[1].rect.height, fs.plot.height, 1e-2),
           "a 100% stack fills the plot on a 0..1 axis");

    ChartSpec two_axes = s;
    two_axes.series = {series("x", {10, 20}), series("y", {5, 5}),
                       series("z", {100, 200}, ChartType::Bar, 1)};
    two_axes.options.extra_yaxes.resize(1);
    const OptionsChartScene ta = scene_of(two_axes);
    NEED(ta.bars.size() == 6);
    expect(ta.bars.size() == 6 && ta.bars[0].rect.right() <= ta.bars[2].rect.x + 1e-3f,
           "stacked columns of different axes are separate stacks side by side");
    expect(near(ta.bars[1].rect.bottom(), ta.bars[0].rect.y, 1e-3),
           "each stack is on its own axis");

    ChartSpec areas;
    areas.type = ChartType::Area;
    areas.options.area_stacked = true;
    areas.series = {series("a", {10, 20, 30}), series("b", {5, 5, 5})};
    const OptionsChartScene as = scene_of(areas);
    NEED(as.series_below.size() == 2 && as.line_points.size() == 2 &&
         as.line_points[1].size() == 3);
    expect(as.series_below[0] == -1 && as.series_below[1] == 0,
           "a stacked area sits on the one before");
    bool stacked = true;
    for (std::size_t c = 0; c < 3; ++c) {
        stacked = stacked &&
                  near(as.line_points[1][c].y, y_of(as, 0, areas.series[0].data[c] + 5.0), 1e-3) &&
                  as.line_points[1][c].y < as.line_points[0][c].y;
    }
    expect(stacked, "the top of a stacked area is the running total");
    ChartSpec unstacked = areas;
    unstacked.options.area_stacked = false;
    unstacked.options.yaxis.reversed = true; // compose without stacking
    expect(scene_of(unstacked).series_below[1] == -1, "unstacked areas have nothing below");
    ChartSpec full_areas = areas;
    full_areas.options.bar.stack_type = ChartStackType::Full;
    const OptionsChartScene fa = scene_of(full_areas);
    NEED(fa.line_points.size() == 2 && fa.line_points[1].size() == 3);
    expect(fa.axes[0].max == 1.0 && near(fa.line_points[1][0].y, fa.plot.y, 1e-3),
           "100% areas end at the top");
}

void colors() {
    ChartSpec s;
    s.type = ChartType::Bar;
    s.series = {series("b", {10, 20, 30, 40})};
    s.series[0].point_colors = {
        {250, 0, 0, 255}, {0, 250, 0, 255}, {0, 0, 250, 255}, {250, 250, 0, 255}};
    const OptionsChartScene sc = scene_of(s);
    expect(has_fill(sc, {250, 0, 0, 255}) && has_fill(sc, {0, 250, 0, 255}) &&
               has_fill(sc, {0, 0, 250, 255}) && has_fill(sc, {250, 250, 0, 255}),
           "each column takes its point colour");
    ChartSpec d;
    d.type = ChartType::Bar;
    d.options.bar.distributed = true;
    d.series = {series("b", {10, 20, 30})};
    const OptionsChartPalette pal = options_chart_palette(d.options);
    const OptionsChartScene ds = scene_of(d);
    expect(has_fill(ds, pal.series[0]) && has_fill(ds, pal.series[1]) &&
               has_fill(ds, pal.series[2]),
           "distributed columns take one palette colour per category");

    ChartSpec a;
    a.type = ChartType::Area;
    a.series = {series("a", {10, 30, 20})};
    a.options.fill.colors = {{10, 200, 10, 255}};
    const OptionsChartScene as = scene_of(a);
    const OptionsChartPalette ap = options_chart_palette(a.options);
    bool stroke = false;
    for (const path::PathShape& shape : as.shapes) {
        stroke = stroke || (shape.paint.stroke && shape.paint.stroke->color.r == ap.series[0].r &&
                            shape.paint.stroke->color.g == ap.series[0].g);
    }
    expect(has_fill(as, {10, 200, 10, 89}) && stroke,
           "an area fills with fill.colors and strokes with the series colour");

    ChartSpec o;
    o.type = ChartType::Bar;
    o.series = {series("b", {10, 20})};
    o.options.fill.opacities = {0.5f};
    const OptionsChartPalette op = options_chart_palette(o.options);
    expect(has_fill(scene_of(o), {op.series[0].r, op.series[0].g, op.series[0].b, 128}),
           "fill.opacities scale a series' fill");

    ChartSpec m;
    m.type = ChartType::Bar;
    m.options.theme.monochrome.enabled = true;
    m.options.theme.monochrome.color = path::Rgba8{40, 100, 200, 255};
    m.options.theme.monochrome.steps = 4;
    const OptionsChartPalette mp = options_chart_palette(m.options);
    expect(mp.series.size() == 4 && mp.series[0].r == 40 && mp.series[3].r > mp.series[0].r,
           "the monochrome ramp is the palette");
    m.options.colors = {{1, 2, 3, 255}};
    expect(options_chart_palette(m.options).series.size() == 1,
           "options.colors wins over monochrome");
    ChartSpec dark;
    dark.options.theme.mode = ChartThemeMode::Dark;
    dark.options.theme.monochrome.enabled = true;
    expect(options_chart_palette(dark.options).series[0].r == 96,
           "unset monochrome colour follows the theme accent");
}

} // namespace

int main() {
    vocabulary();
    validation();
    mixed_scene();
    log_axis_scene();
    reversed_and_placement();
    stacked_variants();
    colors();
    return finish("chart_composed");
}
