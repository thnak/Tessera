// SPDX-License-Identifier: MIT
// Interaction with composed (mixed) options charts (docs/design/chart-axes-composition.md section
// 5): shared and single tooltips across columns, lines and areas, the axis crosshair and its tags,
// hover markers of the line series, legend toggles and zoom on a mixed spec. Pure units with the
// block font; no wall clock.

#include "chart_composed_support.hpp"
#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_overlay.hpp"
#include "tessera/ui/chart/chart_tooltip.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::composed;
using tessera::rendering::path::PointF;

#define NEED(cond)                                                                                 \
    if (!(cond)) {                                                                                 \
        expect(false, "need: " #cond);                                                             \
        return;                                                                                    \
    }

PointF column_x(const OptionsChartScene& sc, std::size_t category, float y) {
    return {sc.plot.x + sc.category_frac[category] * sc.plot.width, y};
}

void tooltips() {
    ChartSpec spec = combo();
    spec.options.tooltip.shared = true;
    const OptionsChartScene sc = scene_of(spec);
    const ChartTooltip tip = build_chart_tooltip(spec, sc, column_x(sc, 1, sc.plot.y + 20.0f));
    NEED(tip.visible && tip.entries.size() == 3);
    expect(tip.title == "Q2" && tip.entries[0].series_name == "Revenue" &&
               tip.entries[0].value == 150.0 && tip.entries[1].series_name == "Margin" &&
               tip.entries[1].value == 18.0 && tip.entries[2].series_name == "Trend" &&
               tip.entries[2].value == 110.0,
           "a shared tooltip lists the column, the line and the area at the category");
    expect(tip.crosshair.vertical &&
               near(tip.crosshair.x, sc.plot.x + sc.plot.width * 0.375f, 1e-3),
           "with a crosshair through the category");
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    expect(tip.entries[1].color.r == pal.series[1].r && tip.entries[2].color.g == pal.series[2].g,
           "entries carry the series colours");

    ChartSpec gap = spec;
    gap.series[1].data[1] = std::nan("");
    const OptionsChartScene gs = scene_of(gap);
    const ChartTooltip gt = build_chart_tooltip(gap, gs, column_x(gs, 1, gs.plot.y + 20.0f));
    expect(gt.visible && gt.entries.size() == 2, "a series with a gap at the category is left out");

    ChartSpec single = combo();
    const OptionsChartScene ss = scene_of(single);
    const ChartTooltip on_line = build_chart_tooltip(single, ss, ss.line_points[1][2]);
    NEED(on_line.visible && on_line.entries.size() == 1);
    expect(on_line.entries[0].series_name == "Margin" && on_line.entries[0].value == 15.0 &&
               on_line.title == "Q3" && near(on_line.position.x, ss.line_points[1][2].x, 1e-3),
           "on a line point the tooltip is that point's, even over a column");
    const ChartBarRect& bar = ss.bars[0];
    const ChartTooltip on_bar =
        build_chart_tooltip(single, ss, {bar.rect.x + bar.rect.width * 0.85f, bar.rect.y + 6.0f});
    NEED(on_bar.visible && on_bar.entries.size() == 1);
    expect(on_bar.entries[0].series_name == "Revenue" && on_bar.entries[0].value == 100.0,
           "on a column it is the column's");
    const auto datum = chart_datum_at(single, ss, ss.line_points[2][1]);
    expect(datum && datum->series_name == "Trend" && datum->value == 110.0,
           "the datum under a point");
    expect(!build_chart_tooltip(single, ss, {ss.plot.x - 5.0f, ss.plot.y}).visible,
           "outside the plot there is no tooltip");

    ChartSpec point_colors = combo();
    point_colors.series[0].point_colors = {
        {250, 0, 0, 255}, {0, 250, 0, 255}, {0, 0, 250, 255}, {250, 250, 0, 255}};
    const OptionsChartScene ps = scene_of(point_colors);
    const ChartBarRect& pb = ps.bars[1];
    const ChartTooltip pt = build_chart_tooltip(
        point_colors, ps, {pb.rect.x + pb.rect.width * 0.5f, pb.rect.bottom() - 2.0f});
    expect(pt.visible && pt.entries[0].color.g == 250 && pt.entries[0].color.r == 0,
           "a column's tooltip swatch is its point colour");

    ChartSpec horizontal;
    horizontal.type = ChartType::Bar;
    horizontal.options.bar.horizontal = true;
    horizontal.options.yaxis.scale = ChartAxisScale::Log;
    horizontal.options.yaxis.min = 1.0;
    horizontal.options.xaxis.categories = {"a", "b", "c"};
    horizontal.series = {series("h", {10, 100, 1000})};
    horizontal.options.tooltip.shared = true;
    const OptionsChartScene hs = scene_of(horizontal);
    const ChartTooltip ht =
        build_chart_tooltip(horizontal, hs, {hs.plot.x + 10.0f, hs.plot.y + hs.plot.height * 0.5f});
    expect(ht.visible && ht.title == "b" && ht.crosshair.horizontal,
           "horizontal composed bars use the y position");
}

void axis_crosshair() {
    ChartSpec spec = combo();
    spec.options.xaxis.crosshair.enabled = true;
    spec.options.yaxis.crosshair.enabled = true;
    const OptionsChartScene sc = scene_of(spec, 480, 320, true);
    const PointF pointer{sc.plot.x + sc.plot.width * 0.4f, sc.plot.y + sc.plot.height * 0.3f};
    const ChartTooltip tip = build_chart_tooltip(spec, sc, pointer);
    NEED(tip.visible);
    expect(tip.crosshair.vertical && tip.crosshair.horizontal &&
               near(tip.crosshair.y, pointer.y, 1e-3),
           "an enabled axis crosshair is a guide through the pointer on each axis");
    ChartOverlayModel model;
    model.tooltip = tip;
    const ChartTextContext ctx = text_context();
    const ChartOverlayDraw with = build_chart_overlay(spec, sc, model, ctx, 480, 320);
    ChartSpec off = spec;
    off.options.xaxis.crosshair.enabled = false;
    off.options.yaxis.crosshair.enabled = false;
    const OptionsChartScene os = scene_of(off, 480, 320, true);
    ChartOverlayModel om;
    om.tooltip = build_chart_tooltip(off, os, pointer);
    const ChartOverlayDraw without = build_chart_overlay(off, os, om, ctx, 480, 320);
    expect(with.runs.size() == without.runs.size() + 2 &&
               with.shapes.size() > without.shapes.size(),
           "each axis crosshair adds a tag");
    const ChartTextRun* x_tag = nullptr;
    const ChartTextRun* y_tag = nullptr;
    for (const ChartTextRun& r : with.runs) {
        x_tag = (r.text == "Q2" && r.y > sc.plot.bottom()) ? &r : x_tag;
        y_tag = (r.x < sc.plot.x && r.y > sc.plot.y && r.y < sc.plot.bottom() &&
                 std::atof(r.text.c_str()) > 0.0)
                    ? &r
                    : y_tag;
    }
    expect(x_tag != nullptr && x_tag->x > sc.plot.x,
           "the x tag names the category under the crosshair, below the plot");
    const double want = sc.axes[0].value_at(1.0 - (pointer.y - sc.plot.y) / sc.plot.height);
    expect(y_tag != nullptr && std::fabs(std::atof(y_tag->text.c_str()) - want) < 0.6,
           "the y tag shows the value at the pointer on the left axis");

    ChartSpec no_label = spec;
    no_label.options.xaxis.crosshair.show_label = false;
    no_label.options.yaxis.crosshair.show_label = false;
    const OptionsChartScene ns = scene_of(no_label, 480, 320, true);
    ChartOverlayModel nm;
    nm.tooltip = build_chart_tooltip(no_label, ns, pointer);
    expect(build_chart_overlay(no_label, ns, nm, ctx, 480, 320).runs.size() == without.runs.size(),
           "show_label off draws only the guides");

    ChartSpec bars;
    bars.type = ChartType::Bar;
    bars.series = {series("b", {10, 20, 30})};
    bars.options.yaxis.crosshair.enabled = true;
    bars.options.tooltip.shared = true;
    const OptionsChartScene bs = scene_of(bars, 400, 260, true);
    ChartOverlayModel bm;
    bm.tooltip =
        build_chart_tooltip(bars, bs, {bs.plot.x + bs.plot.width * 0.5f, bs.plot.y + 30.0f});
    NEED(bm.tooltip.visible);
    ChartSpec plain_bars = bars;
    plain_bars.options.yaxis.crosshair.enabled = false;
    const OptionsChartScene pbs = scene_of(plain_bars, 400, 260, true);
    ChartOverlayModel pm;
    pm.tooltip = build_chart_tooltip(plain_bars, pbs,
                                     {pbs.plot.x + pbs.plot.width * 0.5f, pbs.plot.y + 30.0f});
    const ChartOverlayDraw bar_with = build_chart_overlay(bars, bs, bm, ctx, 400, 260);
    const ChartOverlayDraw bar_without = build_chart_overlay(plain_bars, pbs, pm, ctx, 400, 260);
    expect(bar_with.shapes.size() > bar_without.shapes.size() &&
               bar_with.runs.size() == bar_without.runs.size() + 1,
           "a bar chart keeps its band and adds the y guide and tag when asked");
    ChartSpec line = plain_line({1, 5, 3});
    line.options.yaxis.crosshair.enabled = true; // legacy (not composed) scenes get the tag too
    const OptionsChartScene ls = scene_of(line, 400, 260, true);
    ChartOverlayModel lm;
    lm.tooltip = build_chart_tooltip(line, ls, {ls.plot.x + 50.0f, ls.plot.y + 20.0f});
    NEED(lm.tooltip.visible);
    expect(!ls.composed && lm.tooltip.crosshair.horizontal,
           "an axis crosshair on a plain chart works too");
}

void markers_and_interaction() {
    ChartSpec spec = combo();
    spec.options.tooltip.shared = true;
    ChartInteraction ci(spec);
    const ChartTextContext ctx = text_context();
    ci.set_text_context(ctx);
    const OptionsChartScene sc = build_options_chart_scene(ci.effective_spec(), 480, 320, &ctx);
    ci.set_drawn(&ci.effective_spec(), &sc);
    expect(ci.pointer_move(column_x(sc, 2, sc.plot.y + 10.0f)), "the pointer shows the tooltip");
    const ChartOverlayModel model = ci.overlay_model();
    expect(model.tooltip.visible && model.tooltip.entries.size() == 3 && model.markers.size() == 2,
           "dots on the line and area points, none on the column");
    NEED(model.markers.size() == 2);
    expect(near(model.markers[0].center.y, sc.line_points[1][2].y, 1e-3) &&
               near(model.markers[1].center.y, sc.line_points[2][2].y, 1e-3),
           "at the points of the hovered category");

    expect(ci.legend_click(1) && ci.consume_dirty(), "hiding a series");
    const ChartSpec& eff = ci.effective_spec();
    NEED(eff.series.size() == 2);
    expect(eff.series[1].name == "Trend" && chart_series_kind(eff, 1) == ChartSeriesKind::Area &&
               eff.series[0].y_axis == 0,
           "the remaining series keep their type and axis");
    const OptionsChartScene hidden = build_options_chart_scene(eff, 480, 320, &ctx);
    expect(hidden.composed && hidden.series_kind.size() == 2 && !hidden.shapes.empty(),
           "the chart without the margin still draws");
    expect(ci.legend_click(1), "showing it again");
    expect(ci.effective_spec().series.size() == 3, "back to three series");

    ChartSpec zoomable = combo();
    zoomable.options.zoom.enabled = true;
    zoomable.options.xaxis.categories = {"A", "B", "C", "D", "E", "F"};
    for (ChartSeriesSpec& s : zoomable.series) {
        s.data = {1, 5, 3, 8, 6, 9};
    }
    ChartInteraction zi(zoomable);
    expect(zi.set_view_window({1.0, 4.0}, false), "a window can be set programmatically");
    const ChartSpec& zoomed = zi.effective_spec();
    NEED(!zoomed.series.empty());
    expect(zoomed.series[0].data.size() < 6 &&
               chart_series_kind(zoomed, 1) == ChartSeriesKind::Line &&
               build_options_chart_scene(zoomed, 400, 300).composed,
           "a zoomed mixed spec keeps its kinds and composes");
    ChartInteraction no_zoom(combo());
    expect(!no_zoom.set_view_window({1.0, 3.0}, false), "without zoom enabled there is no window");
}

} // namespace

int main() {
    tooltips();
    axis_crosshair();
    markers_and_interaction();
    return finish("chart_composed_interact");
}
