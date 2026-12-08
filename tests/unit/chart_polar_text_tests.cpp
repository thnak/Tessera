// SPDX-License-Identifier: MIT
//
// The polar chart group (docs/design/chart-polar.md): validation codes, names, labels, the text
// alternative, the data table and tooltips.
//

#include "chart_polar_support.hpp"

namespace {

using namespace tessera::test::chart_polar;

void validation() {
    for (const ChartType t : {ChartType::RadialBar, ChartType::Gauge, ChartType::PolarArea,
                              ChartType::Radar, ChartType::Funnel, ChartType::Pyramid}) {
        expect(chart_type_from_name(chart_type_name(t)) == t, "type names round trip");
        expect(is_polar_type(t), "polar type");
    }
    expect(chart_type_name(ChartType::RadialBar) == "radialBar" &&
               chart_type_name(ChartType::PolarArea) == "polarArea",
           "ApexCharts spellings");
    expect(!is_polar_type(ChartType::Pie) && !is_polar_type(ChartType::Bar),
           "pie is not part of the group");

    ChartSpec ok = make(ChartType::RadialBar, {{80, 50}});
    expect(!has_chart_errors(validate_chart_options(ok)), "a plain radial bar is valid");
    ChartSpec s = ok;
    s.options.polar.start_angle = 500.0f;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_ANGLE"),
           "an angle out of range");
    s = ok;
    s.options.polar.start_angle = 90.0f;
    s.options.polar.end_angle = 80.0f;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_ANGLE"), "an empty dial");
    s = ok;
    s.options.polar.start_angle = -180.0f;
    s.options.polar.end_angle = 360.0f;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_ANGLE"),
           "a dial over a full turn");
    s = ok;
    s.options.polar.hollow_ratio = 0.95f;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_RATIO"), "hollow ratio");
    s = ok;
    s.options.polar.gauge_thickness = 0.0f;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_RATIO"), "gauge thickness");
    s = ok;
    s.options.polar.neck_ratio = 2.0f;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_RATIO"), "neck ratio");
    s = ok;
    s.options.polar.min = 10.0;
    s.options.polar.max = 5.0;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_DOMAIN"), "an inverted domain");
    s = make(ChartType::Gauge, {{5}});
    s.options.polar.thresholds = {{50.0, {}}, {40.0, {}}};
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_DOMAIN"),
           "descending thresholds");
    s = ok;
    s.options.polar.thresholds = {{50.0, {}}};
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_IGNORED",
                    ChartDiagnosticSeverity::Warning),
           "thresholds on a radial bar are ignored");
    s = ok;
    s.options.polar.rings = 99;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_RINGS"), "rings out of range");
    s = make(ChartType::Funnel, {{5, 3}});
    s.options.polar.segment_gap = -1.0f;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_RINGS"), "segment gap");
    s = make(ChartType::Radar, {{1, 2}});
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_SPOKES"),
           "a radar needs three spokes");
    s.options.xaxis.categories = {"a", "b", "c"};
    expect(!has_chart_errors(validate_chart_options(s)), "categories supply the spokes");
    s = make(ChartType::PolarArea, {{1, -2, 3}});
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_NEGATIVE",
                    ChartDiagnosticSeverity::Warning),
           "a negative value warns");
    s = make(ChartType::Funnel, {std::vector<double>(70, 1.0)});
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_ITEMS",
                    ChartDiagnosticSeverity::Warning),
           "too many items warn");
    s = make(ChartType::Gauge, {{1}, {2}});
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_IGNORED",
                    ChartDiagnosticSeverity::Warning),
           "extra series are ignored");
    s = ok;
    s.options.zoom.enabled = true;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_ZOOM_IGNORED",
                    ChartDiagnosticSeverity::Warning),
           "zoom does not apply");
    s = ok;
    s.options.fill.type = ChartFillType::Pattern;
    const auto d = validate_chart_options(s);
    expect(d.empty(), "a pattern on a radial bar is drawn: no diagnostics");
    s = make(ChartType::Radar, {{1, 2, 3}});
    s.options.fill.type = ChartFillType::Pattern;
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_POLAR_IGNORED",
                    ChartDiagnosticSeverity::Warning) &&
               !has_code(validate_chart_options(s), "TESSERA_CHART_FILL_IGNORED",
                         ChartDiagnosticSeverity::Warning),
           "a radar pattern warns once, from the polar check");
    s.series.clear();
    expect(has_code(validate_chart_options(s), "TESSERA_CHART_NO_SERIES"), "no series");
}

void text() {
    ChartSpec s = make(ChartType::Funnel, {{100, 50, 25}}, {"Visits", "Carts"});
    const PolarLayout l = layout_polar(s, params());
    expect(polar_item_name(s, 0) == "Visits" && polar_item_name(s, 2) == "Item 3",
           "item names fall back");
    expect(polar_series_name(s, 0) == "S1" && polar_series_name(s, 4) == "Series 5",
           "series names fall back");
    expect(polar_mark_label(s, l, 1) == "Carts: 50 (29%)", "a point label has value and share");
    expect(polar_mark_label(s, l, 9).empty(), "no label for a missing mark");
    s.options.data_labels.format.number.prefix = "$";
    expect(polar_mark_label(s, l, 0).starts_with("Visits: $100"),
           "labels use the data label format");
    const std::string d = describe_polar_chart(s);
    expect(d.starts_with("funnel chart: ") && d.find("Visits $100") != std::string::npos &&
               d.find("Item 3 $25") != std::string::npos,
           "the text alternative lists every item");
    s.options.title.text = "Sales funnel";
    expect(describe_polar_chart(s).starts_with("Sales funnel. funnel chart"), "the title leads");
    const PolarDataTable t = polar_data_table(s);
    expect(t.header.size() == 2 && t.header[1] == "S1" && t.rows.size() == 3 &&
               t.rows[1][0] == "Carts" && t.rows[1][1] == "$50",
           "the data table has a row per item");

    ChartSpec r = make(ChartType::Radar, {{1, 2, 3}, {3, 2, 1}}, {"x", "y", "z"});
    const PolarLayout rl = layout_polar(r, params());
    expect(polar_mark_label(r, rl, 4) == "S2, y: 2", "a radar label names series and axis");
    const PolarDataTable rt = polar_data_table(r);
    expect(rt.header.size() == 3 && rt.rows.size() == 3 && rt.rows[2][2] == "1",
           "radar table: spokes by series");
    expect(describe_polar_chart(r).find("S2 y 2") != std::string::npos, "radar description");

    ChartSpec g = make(ChartType::Gauge, {{72}});
    g.series[0].name = "Speed";
    const PolarLayout gl = layout_polar(g, params());
    expect(polar_mark_label(g, gl, 0) == "Speed: 72", "gauge label");
    expect(describe_polar_chart(g) == "gauge chart: Speed 72 of 0 to 100", "gauge description");
    expect(describe_polar_chart(make(ChartType::Bar, {{1}})).empty(),
           "non-polar types have no polar text");

    ChartSpec big = make(ChartType::RadialBar, {std::vector<double>(64, 5.0)});
    expect(polar_data_table(big).rows.size() == 64, "the table lists every item");
    const OptionsChartPalette pal = options_chart_palette(s.options);
    const ChartTooltip tip = polar_tooltip(s, l, 1, pal);
    expect(tip.visible && tip.title == "S1" && tip.entries.size() == 1 &&
               tip.entries[0].series_name == "Carts" && near(tip.position.y, l.marks[1].anchor.y),
           "tooltip of a point");
    const ChartTooltip rtip = polar_tooltip(r, rl, 1, options_chart_palette(r.options));
    expect(rtip.title == "y" && rtip.entries.size() == 2 && rtip.entries[1].series_name == "S2",
           "a radar tooltip lists every series at the spoke");
    expect(!polar_tooltip(r, rl, 99, pal).visible, "no tooltip for a missing mark");
}

} // namespace

int main() {
    validation();
    text();
    return finish("chart_polar_text");
}
