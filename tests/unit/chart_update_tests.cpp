// SPDX-License-Identifier: MIT
// The dynamic update API (updateSeries, updateOptions, appendData), the no-data and loading
// states and the responsive rules of the options chart (parity doc sections 3 and 6). Pure
// record functions, then the raster. Explicit dt, no wall clock.

#include "chart_anim_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_responsive.hpp"
#include "tessera/ui/chart/chart_update.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace tessera::test::chart_anim;
using tessera::test::chart_text::BlockBackend;

constexpr std::uint32_t kW = 200;
constexpr std::uint32_t kH = 108;

chart::ChartSpec bar_spec(bool animated = true) {
    chart::ChartSpec spec;
    spec.type = chart::ChartType::Bar;
    spec.series = {{"A", {10, 20, 15, 5}, {}}, {"B", {8, 12, 9, 14}, {}}};
    spec.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    spec.options.animations = animated ? linear_animations() : chart::chart_animations_off();
    return spec;
}

chart::OptionsChartConfig config_for(const chart::ChartSpec& spec,
                                     const chart::ChartTextBackend* text = nullptr,
                                     float scale = 1.0f, std::uint32_t w = kW,
                                     std::uint32_t h = kH) {
    chart::OptionsChartConfig c;
    c.width = w;
    c.height = h;
    c.spec = spec;
    c.text.backend = text;
    c.text.scale = scale;
    return c;
}

std::vector<float> static_fingerprint(chart::ChartSpec spec) {
    spec.options.animations = chart::chart_animations_off();
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(spec));
    (void)raster.update();
    return fingerprint(rec.drawn);
}

bool has_code(const std::vector<chart::ChartDiagnostic>& d, const char* code,
              chart::ChartDiagnosticSeverity severity) {
    return std::ranges::any_of(d, [&](const chart::ChartDiagnostic& x) {
        return x.code == code && x.severity == severity;
    });
}

void pure_update_functions() {
    chart::ChartSpec spec = bar_spec();
    spec.options.title.text = "Sales";
    const chart::ChartSpec replaced = chart::chart_with_series(spec, {{"Z", {1, 2}, {}}});
    expect(replaced.series.size() == 1 && replaced.series[0].name == "Z" &&
               replaced.options.title.text == "Sales",
           "updateSeries replaces the series and keeps the options");
    chart::ChartOptions options;
    options.title.text = "Other";
    const chart::ChartSpec reopened = chart::chart_with_options(spec, options);
    expect(reopened.options.title.text == "Other" && reopened.series.size() == 2,
           "updateOptions replaces the options and keeps the series");

    chart::ChartAppend add;
    add.series = 0;
    add.values = {30};
    add.categories = {"Q5"};
    const auto grown = chart::chart_with_appended(spec, add);
    expect(grown && grown->series[0].data.size() == 5 && grown->series[1].data.size() == 4 &&
               grown->options.xaxis.categories.size() == 5 &&
               grown->options.xaxis.categories[4] == "Q5",
           "appendData adds to one series and names the new category");
    add.max_points = 4;
    const auto window = chart::chart_with_appended(spec, add);
    expect(window && window->series[0].data == std::vector<double>({20, 15, 5, 30}) &&
               window->series[1].data == std::vector<double>({12, 9, 14}) &&
               window->options.xaxis.categories ==
                   std::vector<std::string>({"Q2", "Q3", "Q4", "Q5"}),
           "a window drops the oldest positions of every series and of the category names");
    chart::ChartSpec scatter;
    scatter.type = chart::ChartType::Scatter;
    scatter.series = {{"S", {}, {{1, 1}, {2, 2}, {3, 3}}}, {"T", {}, {{1, 5}}}};
    chart::ChartAppend pts;
    pts.series = 0;
    pts.points = {{4, 4}};
    pts.max_points = 3;
    const auto slid = chart::chart_with_appended(scatter, pts);
    expect(slid && slid->series[0].points.size() == 3 && slid->series[0].points[0].x == 2.0 &&
               slid->series[1].points.size() == 1,
           "a scatter window slides the target series only");
    add.series = 9;
    expect(!chart::chart_with_appended(spec, add).has_value(), "a missing series is refused");
    expect(!chart::chart_with_appended(spec, chart::ChartAppend{}).has_value(),
           "an empty append is refused");
}

void raster_updates() {
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(bar_spec()));
    (void)raster.update();
    (void)raster.advance(5000.0);
    (void)raster.update();

    std::vector<chart::ChartSeriesSpec> next{{"A", {12, 25, 10, 8}, {}}, {"B", {8, 12, 9, 14}, {}}};
    expect(raster.update_series(next) && raster.update().changed && raster.animating(),
           "updateSeries tweens by default");
    (void)raster.advance(250.0);
    rec.clear();
    (void)raster.update();
    chart::ChartSpec target = bar_spec();
    target.series[0].data = {12, 25, 10, 8};
    expect(fingerprint(rec.drawn) != static_fingerprint(target), "the mid frame is not the end");
    (void)raster.advance(5000.0);
    rec.clear();
    (void)raster.update();
    expect(fingerprint(rec.drawn) == static_fingerprint(target), "the tween ends on the new data");

    next[0].data = {1, 2, 3, 4};
    rec.clear();
    expect(raster.update_series(next, false) && raster.update().changed && !raster.animating(),
           "animate = false snaps");
    target.series[0].data = {1, 2, 3, 4};
    expect(fingerprint(rec.drawn) == static_fingerprint(target), "to the new data at once");

    chart::ChartOptions options = bar_spec().options;
    options.colors = {{200, 30, 30, 255}, {30, 200, 30, 255}};
    expect(raster.update_options(options, false) && raster.update().changed,
           "updateOptions applies new options");
    bool red = false;
    rec.clear();
    raster.invalidate();
    (void)raster.update();
    for (const path::PathShape& s : rec.drawn) {
        red = red || (s.paint.fill && s.paint.fill->r == 200 && s.paint.fill->g == 30);
    }
    expect(red, "the new palette is drawn");

    chart::ChartOptions bad = options;
    bad.yaxis.tick_amount = 1;
    std::vector<chart::ChartDiagnostic> diagnostics;
    expect(!raster.update_options(bad, true, &diagnostics) &&
               has_code(diagnostics, "TESSERA_CHART_TICK_AMOUNT",
                        chart::ChartDiagnosticSeverity::Error) &&
               raster.spec().options.yaxis.tick_amount == 6,
           "an invalid update is refused with diagnostics and the old spec kept");

    chart::ChartAppend add;
    add.series = 0;
    add.values = {9};
    add.categories = {"Q5"};
    const std::size_t before = raster.scene().bars.size();
    expect(raster.append_data(add) && raster.update().changed, "appendData");
    expect(raster.scene().bars.size() == before + 1 && raster.animating(),
           "the new category has a bar for the series that has a value and enters with a tween");
    (void)raster.advance(5000.0);
    add.max_points = 5;
    expect(raster.append_data(add, false) && raster.update().changed &&
               raster.scene().categories == 5 && !raster.animating(),
           "a window keeps five categories, snapped");
    std::vector<chart::ChartDiagnostic> why;
    add.series = 7;
    expect(!raster.append_data(add, true, &why) &&
               has_code(why, "TESSERA_CHART_APPEND", chart::ChartDiagnosticSeverity::Error),
           "appendData to a missing series is an error");
}

void empty_states() {
    chart::ChartSpec none;
    none.type = chart::ChartType::Bar;
    expect(!chart::chart_has_data(none) &&
               chart::chart_empty_state(none) == chart::ChartEmptyState::None,
           "no data alone is not a state unless asked");
    expect(has_code(chart::validate_chart_options(none), "TESSERA_CHART_NO_SERIES",
                    chart::ChartDiagnosticSeverity::Error),
           "an empty spec is an error by default");
    none.options.no_data.enabled = true;
    expect(!chart::has_chart_errors(chart::validate_chart_options(none)) &&
               has_code(chart::validate_chart_options(none), "TESSERA_CHART_NO_SERIES",
                        chart::ChartDiagnosticSeverity::Warning) &&
               chart::chart_empty_state(none) == chart::ChartEmptyState::NoData,
           "with no_data.enabled the same spec is a warning and the NoData state");
    chart::ChartSpec nan = bar_spec();
    for (auto& s : nan.series) {
        s.data.assign(4, std::nan(""));
    }
    nan.options.no_data.enabled = true;
    expect(!chart::chart_has_data(nan) &&
               chart::chart_empty_state(nan) == chart::ChartEmptyState::NoData,
           "a spec of only gaps has no data");
    chart::ChartSpec loading = bar_spec();
    loading.options.loading.enabled = true;
    expect(chart::chart_empty_state(loading) == chart::ChartEmptyState::Loading,
           "loading wins over data");

    expect(chart::chart_loading_pulse(0.0, 1000.0, false) == 0.35f &&
               near(chart::chart_loading_pulse(500.0, 1000.0, false), 0.75) &&
               near(chart::chart_loading_pulse(250.0, 1000.0, false), 0.55) &&
               chart::chart_loading_pulse(1000.0, 1000.0, false) == 0.35f &&
               near(chart::chart_loading_pulse(1250.0, 1000.0, false), 0.55) &&
               chart::chart_loading_pulse(123.0, 1000.0, true) == 0.55f,
           "the pulse is a triangle wave between 0.35 and 0.75, still under reduced motion");

    const BlockBackend backend;
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(none, &backend));
    expect(raster.empty_state() == chart::ChartEmptyState::NoData || raster.update().changed,
           "an empty spec builds");
    (void)raster.update();
    expect(raster.empty_state() == chart::ChartEmptyState::NoData && !raster.animating() &&
               raster.scene().bars.empty(),
           "the raster is in the no-data state");
    const auto px = [&](std::uint32_t x, std::uint32_t y) {
        return raster.pixels().data() + (static_cast<std::size_t>(y) * kW + x) * 4U;
    };
    expect(px(100, 54)[3] == 255 && px(100, 54)[0] < 100, "the message is inked at the centre");
    expect(px(100, 20)[3] == 0, "and nothing else is on the chart");
    expect(chart::describe_options_chart(none).find("No data") != std::string::npos,
           "the text alternative says no data");
    expect(!raster.set_hover_point({100.0f, 54.0f}) && !raster.key_at({100.0f, 54.0f}),
           "an empty chart has nothing to hover");

    // Data arrives: the chart leaves the state and draws its initial animation.
    chart::ChartSpec live = bar_spec();
    live.options.no_data.enabled = true;
    std::vector<chart::ChartSeriesSpec> series = live.series;
    expect(raster.update_options(live.options) && raster.update_series(series), "data arrives");
    (void)raster.update();
    expect(raster.empty_state() == chart::ChartEmptyState::None && raster.animating() &&
               raster.scene().bars.size() == 8,
           "the chart leaves the state and starts its initial draw");
    (void)raster.advance(5000.0);
    expect(raster.update_series({}, false) && raster.update().changed &&
               raster.empty_state() == chart::ChartEmptyState::NoData,
           "and removing the data returns to the message");
}

void loading_state() {
    const BlockBackend backend;
    chart::ChartSpec spec = bar_spec();
    spec.options.loading.enabled = true;
    spec.options.loading.period_ms = 1000.0;
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(spec, &backend));
    rec.clear();
    (void)raster.update();
    expect(raster.empty_state() == chart::ChartEmptyState::Loading && raster.animating(),
           "loading pulses: it asks for frames");
    const std::vector<float> first = fingerprint(rec.drawn);
    expect(raster.advance(500.0), "time moves the pulse");
    rec.clear();
    (void)raster.update();
    expect(fingerprint(rec.drawn) != first, "the skeleton changes opacity with the pulse");
    expect(raster.advance(500.0), "a full period");
    rec.clear();
    (void)raster.update();
    expect(fingerprint(rec.drawn) == first, "wraps back to the first frame exactly");
    expect(chart::describe_options_chart(spec).find("Loading") != std::string::npos,
           "the text alternative says loading");

    RecordingRasterizer rec2;
    chart::OptionsChartRaster still(rec2, config_for(spec, &backend));
    still.set_reduced_motion(true);
    (void)still.update();
    expect(!still.animating() && !still.advance(300.0), "reduced motion holds a still skeleton");
    chart::ChartSpec off = spec;
    off.options.animations = chart::chart_animations_off();
    RecordingRasterizer rec3;
    chart::OptionsChartRaster disabled(rec3, config_for(off, &backend));
    (void)disabled.update();
    expect(!disabled.animating(), "animations off: a still skeleton");

    // The skeleton follows the kind of chart.
    for (const chart::ChartType type :
         {chart::ChartType::Line, chart::ChartType::Area, chart::ChartType::Scatter}) {
        chart::ChartSpec k = bar_spec();
        k.type = type;
        if (type == chart::ChartType::Scatter) {
            k.series = {{"S", {}, {{1, 1}, {2, 3}}}};
        }
        k.options.loading.enabled = true;
        RecordingRasterizer r;
        chart::OptionsChartRaster kr(r, config_for(k, &backend));
        (void)kr.update();
        expect(r.drawn.size() >= 2, "a skeleton shape is drawn for every kind");
    }
    spec.options.loading.period_ms = 50.0;
    expect(has_code(chart::validate_chart_options(spec), "TESSERA_CHART_EMPTY_STATE",
                    chart::ChartDiagnosticSeverity::Error),
           "a loading period under 200 ms is an error");
}

void responsive_rules() {
    chart::ChartResponsiveRule by_width;
    by_width.max_width = 320.0f;
    expect(chart::chart_responsive_matches(by_width, 320.0) &&
               !chart::chart_responsive_matches(by_width, 320.5) &&
               !chart::chart_responsive_matches(by_width, std::nan("")),
           "max_width is inclusive and an unmeasured width matches nothing");
    chart::ChartResponsiveRule by_class;
    by_class.size_class = tessera::ui::responsive::SizeClass::Compact;
    expect(chart::chart_responsive_matches(by_class, 599.0) &&
               !chart::chart_responsive_matches(by_class, 600.0) &&
               chart::chart_responsive_matches(by_class, std::nan("")),
           "a size class matches its bucket; the unmeasured chart is compact");
    by_class.size_class = tessera::ui::responsive::SizeClass::Medium;
    expect(chart::chart_responsive_matches(by_class, 600.0) &&
               chart::chart_responsive_matches(by_class, 839.0) &&
               !chart::chart_responsive_matches(by_class, 840.0),
           "medium is 600 to 839");
    expect(!chart::chart_responsive_matches(chart::ChartResponsiveRule{}, 100.0),
           "a rule with neither never matches");

    chart::ChartSpec spec = bar_spec();
    spec.options.title = {"Title", chart::ChartTextAlign::Left, 16.0f};
    spec.options.xaxis.title.text = "Quarter";
    spec.options.yaxis.title.text = "Revenue";
    spec.options.data_labels.enabled = true;
    chart::ChartResponsiveRule small;
    small.max_width = 400.0f;
    small.apply.legend_show = false;
    small.apply.data_labels_enabled = false;
    small.apply.title_show = false;
    small.apply.x_title_show = false;
    small.apply.y_tick_amount = 3;
    small.apply.font_scale = 0.5f;
    chart::ChartResponsiveRule tiny;
    tiny.max_width = 250.0f;
    tiny.apply.legend_show = true; // a later rule wins
    tiny.apply.marker_size = 2.0f;
    spec.options.responsive = {small, tiny};

    const chart::ChartSpec wide = chart::resolve_chart_responsive(spec, 800.0);
    expect(wide.options.legend.show && wide.options.data_labels.enabled &&
               wide.options.title.text == "Title" && wide.options.responsive.empty(),
           "a wide chart keeps its options and drops the rules");
    const chart::ChartSpec narrow = chart::resolve_chart_responsive(spec, 300.0);
    expect(!narrow.options.legend.show && !narrow.options.data_labels.enabled &&
               narrow.options.title.text.empty() && narrow.options.xaxis.title.text.empty() &&
               narrow.options.yaxis.title.text.empty() && narrow.options.yaxis.tick_amount == 3 &&
               near(narrow.options.legend.font_size, 6.0) && narrow.options.markers.size == 0.0f,
           "a matching rule applies its overrides (the font scale clamps at 6 px)");
    const chart::ChartSpec tiny_spec = chart::resolve_chart_responsive(spec, 200.0);
    expect(tiny_spec.options.legend.show && tiny_spec.options.markers.size == 2.0f &&
               !tiny_spec.options.data_labels.enabled,
           "rules apply in order and the later wins");
    const chart::ChartSpec twice = chart::resolve_chart_responsive(tiny_spec, 200.0);
    expect(twice.options.legend.font_size == tiny_spec.options.legend.font_size,
           "resolving again changes nothing (the font scale does not apply twice)");

    const BlockBackend backend;
    chart::ChartSpec legend = bar_spec(false);
    chart::ChartResponsiveRule hide;
    hide.max_width = 320.0f;
    hide.apply.legend_show = false;
    legend.options.responsive = {hide};
    RecordingRasterizer rec;
    chart::OptionsChartRaster narrow_raster(rec, config_for(legend, &backend));
    (void)narrow_raster.update();
    expect(narrow_raster.scene().text.legend_hits.empty() &&
               !narrow_raster.spec().options.legend.show,
           "a 200 px chart hides its legend");
    chart::OptionsChartRaster wide_raster(rec, config_for(legend, &backend, 1.0f, 400, kH));
    (void)wide_raster.update();
    expect(wide_raster.scene().text.legend_hits.size() == 2, "a 400 px chart shows it");
    chart::OptionsChartRaster hi_dpi(rec, config_for(legend, &backend, 2.0f, 400, 216));
    (void)hi_dpi.update();
    expect(hi_dpi.scene().text.legend_hits.empty(),
           "the rule matches logical pixels: 400 device pixels at scale 2 is 200");
    std::vector<chart::ChartSeriesSpec> fresh{{"A", {1, 2, 3}, {}}, {"B", {3, 2, 1}, {}}};
    expect(narrow_raster.update_series(fresh, false) && !narrow_raster.spec().options.legend.show,
           "an update keeps the rules (resolved from the authored spec)");

    spec.options.responsive[0].apply.font_scale = 5.0f;
    expect(has_code(chart::validate_chart_options(spec), "TESSERA_CHART_RESPONSIVE",
                    chart::ChartDiagnosticSeverity::Error),
           "a font scale outside 0.5..2 is an error");
}

} // namespace

int main() {
    pure_update_functions();
    raster_updates();
    empty_states();
    loading_state();
    responsive_rules();
    return finish("chart_update");
}
