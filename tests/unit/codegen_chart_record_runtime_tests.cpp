// SPDX-License-Identifier: MIT
//
// ADR-103, the first consumer: `<Chart type options series />` written as TSX, compiled from the
// real `packages/tessera-ui/Chart.tsx`. The page's generated headers are built against the
// component runtime, and `chart_spec_from_records` maps what the `Chart` instances hold to a
// `ChartSpec`: every option group of the TSX record reaches the C++ options, a series with
// `points` is scatter data, an omitted group keeps the C++ default, and a bad name is a
// `TESSERA_CHART_RECORD_VALUE` diagnostic that leaves the default in place.

#include "ChartRecordPage.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_record.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <string_view>

namespace {

namespace chart = tessera::ui::chart;
namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

chart::ChartRecordResult map(const demo::Chart& instance) {
    return chart::chart_spec_from_records(instance.type(), instance.options(), instance.series());
}

bool has_diagnostic(const chart::ChartRecordResult& result, std::string_view path) {
    for (const chart::ChartDiagnostic& diagnostic : result.diagnostics) {
        if (diagnostic.path == path && diagnostic.code == "TESSERA_CHART_RECORD_VALUE") {
            return true;
        }
    }
    return false;
}

void test_bar_chart_maps_every_group() {
    demo::ChartRecordPage page;
    ui::Node root(1000);
    page.build(root);
    const chart::ChartRecordResult result = map(page.child_2());
    const chart::ChartSpec& spec = result.spec;
    const chart::ChartOptions& o = spec.options;

    check(spec.type == chart::ChartType::Bar, "type is bar");
    check(spec.series.size() == 2 && spec.series[0].name == "Revenue" &&
              spec.series[0].data.size() == 3 && spec.series[0].data[1] == -5.0 &&
              spec.series[1].name == "Cost" && spec.series[1].points.empty(),
          "series keep their names and category data");
    check(o.xaxis.categories.size() == 3 && o.xaxis.categories[2] == "Q3" &&
              o.xaxis.title.text == "Quarter",
          "xaxis categories and title");
    check(o.yaxis.min.has_value() && *o.yaxis.min == -10.0 && o.yaxis.max.has_value() &&
              *o.yaxis.max == 20.0 && o.yaxis.tick_amount == 6,
          "yaxis bounds and tickAmount");
    check(o.bar.stacked && o.bar.stack_type == chart::ChartStackType::Full &&
              o.bar.column_width == 60.0f && o.bar.border_radius == 4.0f && !o.bar.horizontal,
          "bar group; an omitted member keeps its default");
    check(o.legend.show && o.legend.position == chart::ChartLegendPosition::Top, "legend");
    check(!o.data_labels.enabled, "dataLabels");
    check(o.tooltip.shared && o.tooltip.follow_cursor && o.tooltip.enabled, "tooltip");
    check(o.grid.row_stripes && o.grid.stroke_dash_array.size() == 2 &&
              o.grid.stroke_dash_array[0] == 4.0f,
          "grid");
    check(o.stroke.width == 3.0f && o.stroke.curve == chart::ChartCurve::Smooth &&
              o.stroke.dash_array.size() == 1,
          "stroke");
    check(o.markers.size == 4.0f && o.markers.shape == chart::ChartMarkerShape::Diamond, "markers");
    check(o.fill.type == chart::ChartFillType::Gradient && o.fill.opacity.has_value() &&
              std::abs(*o.fill.opacity - 0.8f) < 1e-6f,
          "fill");
    check(o.theme.mode == chart::ChartThemeMode::Dark, "theme");
    check(o.animations.enabled && o.animations.speed_ms == 400.0 && !o.animations.gradually &&
              o.animations.dynamic,
          "animations; an omitted member keeps its default");
    check(o.title.text == "Sales" && o.title.align == chart::ChartTextAlign::Center, "title");
    check(o.subtitle.text.empty(), "an omitted subtitle stays empty");
    check(o.colors.size() == 3 && o.colors[0].r == 0x3b && o.colors[0].a == 255 &&
              o.colors[1].r == 0xef && o.colors[1].a == 0x80 && o.colors[2].g == 255,
          "colours parse in #RRGGBB, #RRGGBBAA and #RGB");
    check(result.diagnostics.size() == 1 && has_diagnostic(result, "options.colors"),
          "the unparsable colour is one diagnostic and is skipped");
}

void test_scatter_chart_reads_points() {
    demo::ChartRecordPage page;
    ui::Node root(1001);
    page.build(root);
    const chart::ChartRecordResult result = map(page.child_3());
    const chart::ChartSpec& spec = result.spec;
    check(spec.type == chart::ChartType::Scatter, "type is scatter");
    check(spec.series.size() == 1 && spec.series[0].data.empty() &&
              spec.series[0].points.size() == 2,
          "a series with points is scatter data");
    if (spec.series.size() == 1 && spec.series[0].points.size() == 2) {
        const auto& points = spec.series[0].points;
        check(points[0].x == 1.0 && points[0].y == 2.0 && std::isnan(points[0].z),
              "an omitted z stays NaN");
        check(points[1].y == 3.5 && points[1].z == 4.0, "a set z arrives");
    }
    check(result.diagnostics.empty(), "no diagnostics for an omitted options record");
    const chart::ChartOptions defaults;
    check(spec.options.yaxis.tick_amount == defaults.yaxis.tick_amount &&
              spec.options.legend.show == defaults.legend.show,
          "an omitted options record keeps the C++ defaults");
}

void test_bad_names_are_diagnostics() {
    chart::ChartRecordResult none = chart::chart_spec_from_records(
        "pie3d", demo::gen::ChartOptionsRec{}, std::vector<demo::gen::ChartSeriesRec>{});
    check(has_diagnostic(none, "type") &&
              none.diagnostics[0].severity == chart::ChartDiagnosticSeverity::Error,
          "an unknown chart type is an Error diagnostic");
    check(chart::chart_spec_from_records("", demo::gen::ChartOptionsRec{},
                                         std::vector<demo::gen::ChartSeriesRec>{})
                  .spec.type == chart::ChartType::Bar,
          "an empty type is the default");

    demo::gen::ChartOptionsRec options;
    options.bar = demo::gen::ChartBarRec{};
    options.bar->stackType = "sideways";
    options.theme = demo::gen::ChartThemeRec{};
    options.theme->mode = "sepia";
    const chart::ChartRecordResult result =
        chart::chart_spec_from_records("line", options, std::vector<demo::gen::ChartSeriesRec>{});
    check(has_diagnostic(result, "options.bar.stackType") &&
              has_diagnostic(result, "options.theme.mode"),
          "an unknown choice is a diagnostic naming its path");
    check(result.spec.options.bar.stack_type == chart::ChartStackType::Normal &&
              result.spec.options.theme.mode == chart::ChartThemeMode::Light,
          "the member keeps its default");
}

void test_colour_parser() {
    check(!chart::chart_color_from_text("").has_value() &&
              !chart::chart_color_from_text("fff").has_value() &&
              !chart::chart_color_from_text("#ffff").has_value() &&
              !chart::chart_color_from_text("#gg0000").has_value(),
          "a colour needs # and 3, 6 or 8 hex digits");
    const auto upper = chart::chart_color_from_text("#AbCdEf");
    check(upper.has_value() && upper->r == 0xab && upper->g == 0xcd && upper->b == 0xef,
          "hex digits are case-insensitive");
}

} // namespace

int main() {
    test_bar_chart_maps_every_group();
    test_scatter_chart_reads_points();
    test_bad_names_are_diagnostics();
    test_colour_parser();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen chart record runtime tests passed\n";
    return 0;
}
