// SPDX-License-Identifier: MIT
//
// Tooltip and crosshair model, legend model and keyboard navigation of an options chart, plus the
// validation of the interaction options. Pure units over build_options_chart_scene: no rasterizer,
// no clock.

#include "tessera/ui/chart/chart_keynav.hpp"
#include "tessera/ui/chart/chart_legend.hpp"
#include "tessera/ui/chart/chart_tooltip.hpp"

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

using namespace tessera::ui::chart;
using tessera::rendering::path::PointF;

constexpr std::uint32_t kW = 240;
constexpr std::uint32_t kH = 140;

ChartSpec bar_spec() {
    ChartSpec s;
    s.type = ChartType::Bar;
    s.series = {{"Sales", {10, 20, 15}, {}}, {"Cost", {5, 8, 12}, {}}};
    s.options.xaxis.categories = {"Q1", "Q2", "Q3"};
    return s;
}

ChartSpec line_spec() {
    ChartSpec s;
    s.type = ChartType::Line;
    s.series = {{"Up", {1, 2, 3, 4}, {}}, {"Down", {4, 3, 2, 1}, {}}};
    s.options.xaxis.categories = {"a", "b", "c", "d"};
    return s;
}

PointF centre(const tessera::rendering::rhi::Rect& r) {
    return {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
}

void bar_tooltips() {
    ChartSpec spec = bar_spec();
    const OptionsChartScene scene = build_options_chart_scene(spec, kW, kH);
    expect(!scene.bars.empty(), "scene has bars");
    const ChartBarRect& bar = scene.bars[2]; // category 1, series 0 (category-major order)
    const PointF over = centre(bar.rect);

    ChartTooltip tip = build_chart_tooltip(spec, scene, over);
    expect(tip.visible && tip.entries.size() == 1, "non-shared: the one bar under the pointer");
    expect(tip.entries[0].series_name == "Sales" && tip.entries[0].value_text == "20" &&
               tip.entries[0].index == 1,
           "series name, formatted value, category");
    expect(tip.title == "Q2", "the category name is the title");
    expect(tip.crosshair.vertical && !tip.crosshair.horizontal && tip.crosshair.x == bar.anchor.x,
           "vertical crosshair at the bar");
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    expect(tip.entries[0].color.r == pal.series[0].r && tip.entries[0].color.b == pal.series[0].b,
           "the series colour");
    expect(tip.position.x == bar.anchor.x && tip.position.y == bar.anchor.y,
           "anchored at the bar end");

    spec.options.tooltip.shared = true;
    tip = build_chart_tooltip(spec, scene, over);
    expect(tip.visible && tip.entries.size() == 2, "shared: every series at the category");
    expect(tip.entries[0].series == 0 && tip.entries[1].series == 1 &&
               tip.entries[1].value_text == "8",
           "in series order");
    expect(tip.crosshair.vertical, "shared crosshair is a vertical line");

    spec.options.tooltip.enabled = false;
    expect(!build_chart_tooltip(spec, scene, over).visible, "disabled");
    spec.options.tooltip.enabled = true;
    expect(!build_chart_tooltip(spec, scene, {-5.0f, -5.0f}).visible, "outside the plot");

    spec.options.tooltip.follow_cursor = true;
    tip = build_chart_tooltip(spec, scene, over);
    expect(tip.position.x == over.x && tip.position.y == over.y, "follow cursor");
    spec.options.tooltip.fixed = true;
    spec.options.tooltip.fixed_x = 10.0f;
    spec.options.tooltip.fixed_y = 4.0f;
    tip = build_chart_tooltip(spec, scene, over);
    expect(tip.position.x == scene.plot.x + 10.0f && tip.position.y == scene.plot.y + 4.0f,
           "fixed wins over follow cursor");
}

void line_tooltips() {
    ChartSpec spec = line_spec();
    const OptionsChartScene scene = build_options_chart_scene(spec, kW, kH);
    const PointF p1 = scene.line_points[0][1];
    ChartTooltip tip = build_chart_tooltip(spec, scene, {p1.x + 3.0f, p1.y});
    expect(tip.visible && tip.entries.size() == 1 && tip.entries[0].index == 1,
           "nearest category in x");
    expect(tip.entries[0].series_name == "Up" && tip.entries[0].value_text == "2",
           "nearest series in y");
    expect(tip.crosshair.vertical && tip.crosshair.horizontal && tip.crosshair.y == p1.y,
           "non-shared crosshair crosses at the point");
    spec.options.tooltip.shared = true;
    tip = build_chart_tooltip(spec, scene, {p1.x - 2.0f, p1.y});
    expect(tip.entries.size() == 2 && tip.entries[1].series_name == "Down" &&
               tip.entries[1].value_text == "3",
           "shared line tooltip lists every series at the category");
    expect(tip.crosshair.vertical && !tip.crosshair.horizontal && tip.crosshair.x == p1.x,
           "snapped vertical crosshair");
    // A gap: the series has no point there.
    spec.series[1].data[1] = std::nan("");
    const OptionsChartScene gappy = build_options_chart_scene(spec, kW, kH);
    tip = build_chart_tooltip(spec, gappy, {p1.x, p1.y});
    expect(tip.entries.size() == 1, "a gap drops the series from the shared tooltip");
}

void scatter_tooltips() {
    ChartSpec spec;
    spec.type = ChartType::Bubble;
    spec.series = {{"A", {}, {{1, 2, 10}, {3, 5, 20}}}};
    const OptionsChartScene scene = build_options_chart_scene(spec, kW, kH);
    expect(scene.marks.size() == 2, "two marks");
    const PointF c = scene.marks[1].center;
    const ChartTooltip tip = build_chart_tooltip(spec, scene, c);
    expect(tip.visible && tip.entries[0].index == 1 && tip.entries[0].value_text == "(3, 5, 20)",
           "scatter value text is the point");
    expect(tip.title == "3" && tip.crosshair.vertical && tip.crosshair.horizontal,
           "x title, cross at the mark");
    const auto datum = chart_datum_at(spec, scene, c);
    expect(datum && datum->index == 1, "chart_datum_at");
    expect(!chart_datum_at(spec, scene, {scene.plot.x, scene.plot.y}), "a miss");
    expect(format_chart_value(12.5) == "12.5" && format_chart_value(1234567.0) == "1.23457e+06" &&
               format_chart_value(std::nan("")) == "NaN",
           "value formatting is locale free");
}

void legend_model() {
    ChartSpec spec = bar_spec();
    spec.series.push_back({"Net", {5, 12, 3}, {}});
    ChartLegendState st(3);
    expect(st.toggle(1) && st.hidden(1) && st.visible_count() == 2, "hide a series");
    expect(!st.set_hidden(1, true), "already hidden");
    expect(st.toggle(0) && !st.toggle(2), "the last visible series cannot be hidden");
    expect(st.toggle(1) && !st.hidden(1), "show it again");
    expect(!st.toggle(9), "out of range");
    expect(st.show_all() && st.visible_count() == 3 && !st.show_all(), "show all");

    ChartLegendState hide(3);
    (void)hide.toggle(0);
    std::vector<std::size_t> kept;
    const ChartSpec out = apply_legend(spec, hide, 0.35f, &kept);
    expect(out.series.size() == 2 && out.series[0].name == "Cost" && kept.size() == 2 &&
               kept[0] == 1,
           "hidden series are filtered before layout");
    const OptionsChartPalette base = options_chart_palette(spec.options);
    expect(out.options.colors.size() == 2 && out.options.colors[0].r == base.series[1].r &&
               out.options.colors[1].b == base.series[2].b,
           "remaining series keep their colour");
    const OptionsChartScene scene = build_options_chart_scene(out, kW, kH);
    expect(scene.bars.size() == 6, "the layout sees two series");

    ChartLegendState hl(3);
    expect(hl.highlight(1) && !hl.highlight(1) && hl.highlighted() == 1, "highlight");
    const ChartSpec dim = apply_legend(spec, hl, 0.5f);
    expect(dim.series.size() == 3 && dim.options.colors[1].a == 255 &&
               dim.options.colors[0].a == 128 && dim.options.colors[2].a == 128,
           "others dim while one is highlighted");
    expect(hl.clear_highlight() && !hl.clear_highlight(), "clear highlight");
    const ChartSpec same = apply_legend(spec, hl);
    expect(same.options.colors.empty() && same.series.size() == 3,
           "no hidden, no highlight: unchanged");
    hl.resize(2);
    expect(hl.size() == 2, "resize follows a series count change");

    const auto items = legend_items(spec, hide);
    expect(items.size() == 3 && items[0].hidden && items[0].name == "Sales" && !items[1].hidden,
           "legend items carry name and state");
    spec.series[2].name.clear();
    expect(legend_items(spec, hide)[2].name == "Series 3", "unnamed series get a number");
}

void keyboard_navigation() {
    ChartSpec spec = bar_spec();
    ChartKeyNav nav;
    expect(!nav.key(ChartSpec{}, ChartKey::Right).handled, "no series: not handled");
    auto r = nav.key(spec, ChartKey::Right);
    expect(r.handled && r.moved && nav.focus() && *nav.focus() == ChartFocus{0, 0},
           "the first arrow focuses the first point");
    expect(nav.key(spec, ChartKey::Right).moved && nav.focus()->index == 1, "right");
    expect(nav.key(spec, ChartKey::End).moved && nav.focus()->index == 2, "end");
    expect(!nav.key(spec, ChartKey::Right).moved, "no wrap at the end");
    expect(nav.key(spec, ChartKey::Down).moved && *nav.focus() == ChartFocus{1, 2},
           "down: next series, same index");
    expect(!nav.key(spec, ChartKey::Down).moved, "no series below");
    expect(nav.key(spec, ChartKey::Home).moved && nav.focus()->index == 0, "home");
    expect(nav.key(spec, ChartKey::Up).moved && nav.focus()->series == 0, "up");
    r = nav.key(spec, ChartKey::Enter);
    expect(r.handled && r.activated && !r.moved, "enter activates the focused point");
    expect(chart_point_label(spec, 1, 2) == "Cost, Q3: 12", "the live text of a point");
    expect(nav.key(spec, ChartKey::Escape).moved && !nav.focus(), "escape clears the focus");
    expect(!nav.key(spec, ChartKey::Enter).activated, "nothing to activate");

    // A gap is skipped.
    spec.series[0].data[1] = std::nan("");
    (void)nav.set_focus(spec, 0, 0);
    expect(nav.key(spec, ChartKey::Right).moved && nav.focus()->index == 2, "gaps are skipped");
    expect(!nav.set_focus(spec, 0, 1) && nav.focus()->index == 2, "a gap cannot take focus");
    spec.series[0].data.resize(1);
    nav.validate(spec);
    expect(!nav.focus(), "a focus that no longer names a point is dropped");

    ChartSpec sc;
    sc.type = ChartType::Scatter;
    sc.series = {{"P", {}, {{1, 2}, {3, 4.5}}}};
    expect(chart_point_label(sc, 0, 1) == "P, point 2: (3, 4.5)", "scatter label");
    expect(chart_point_count(sc, 0) == 2 && chart_point_count(sc, 5) == 0, "point counts");
}

void keynav_children() {
    const ChartSpec spec = bar_spec();
    const OptionsChartScene scene = build_options_chart_scene(spec, kW, kH);
    ChartFocus f{1, 2};
    const auto kids = chart_keynav_children(spec, scene, f);
    expect(kids.size() == 3 && kids[2].focused && kids[2].label == "Cost, Q3: 12",
           "children of the focused series");
    expect(kids[2].bounds.width > 0.0f && kids[0].bounds.height > 0.0f,
           "children carry the drawn bounds");
    expect(chart_keynav_children(spec, scene, std::nullopt, 2).size() == 2, "capped");
    ChartSpec big;
    big.type = ChartType::Line;
    big.series = {{"S", std::vector<double>(500, 1.0), {}}};
    const OptionsChartScene bs = build_options_chart_scene(big, kW, kH);
    const auto windowed = chart_keynav_children(big, bs, ChartFocus{0, 300});
    expect(windowed.size() == kMaxChartKeyNavChildren && windowed.front().point.index <= 300 &&
               windowed.back().point.index >= 300,
           "a window of children around the focus");
}

void option_validation() {
    ChartSpec spec = bar_spec();
    spec.options.zoom.enabled = true;
    spec.options.zoom.min_span = 0.0;
    auto has = [&](const char* code) {
        for (const ChartDiagnostic& d : validate_chart_options(spec)) {
            if (d.code == code) {
                return true;
            }
        }
        return false;
    };
    expect(has("TESSERA_CHART_ZOOM"), "min_span 0 is an error");
    spec.options.zoom.min_span = 0.1;
    expect(!has("TESSERA_CHART_ZOOM") && !has_chart_errors(validate_chart_options(spec)),
           "valid zoom");
    spec.options.selection.enabled = true;
    spec.options.selection.x_min = 5.0;
    spec.options.selection.x_max = 2.0;
    expect(has("TESSERA_CHART_SELECTION"), "selection min must be below max");
    spec.options.selection.x_max = 8.0;
    expect(!has("TESSERA_CHART_SELECTION"), "valid selection");
    spec.options.tooltip.fixed = true;
    spec.options.tooltip.fixed_x = std::nanf("");
    expect(has("TESSERA_CHART_TOOLTIP"), "fixed tooltip position must be finite");
    spec.options.tooltip.fixed_x = 1.0f;
    spec.type = ChartType::Pie;
    spec.series = {{"P", {1, 2}, {}}};
    expect(has("TESSERA_CHART_ZOOM_IGNORED"), "zoom on a pie is a warning");
    for (const ChartDiagnostic& d : validate_chart_options(spec)) {
        if (d.code == "TESSERA_CHART_ZOOM_IGNORED") {
            expect(d.severity == ChartDiagnosticSeverity::Warning, "warning severity");
        }
    }
}

} // namespace

int main() {
    bar_tooltips();
    line_tooltips();
    scatter_tooltips();
    legend_model();
    keyboard_navigation();
    keynav_children();
    option_validation();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("chart_tooltip: ok");
    return 0;
}
