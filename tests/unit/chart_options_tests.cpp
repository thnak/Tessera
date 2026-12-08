// SPDX-License-Identifier: MIT
//
// Options record validation, the bar / scatter / bubble scene geometry and the options ChartSurface
// (docs/design/chart-options-api.md), on the null device with a recording rasterizer. Pixels are
// covered by tests/gpu/chart_options_golden_tests.cpp.

#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <expected>
#include <string>

namespace {

using namespace tessera::ui::chart;
namespace path = tessera::rendering::path;
namespace rhi = tessera::rendering::rhi;

int g_failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

bool near(double a, double b, double tol = 1e-3) {
    return std::fabs(a - b) <= tol;
}

class RecordingRasterizer final : public path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "recording";
    }
    [[nodiscard]] std::expected<path::RasterStats, path::RasterError>
    rasterize(std::span<const path::PathShape> shapes, const path::RasterTarget&) override {
        ++calls;
        shapes_seen = shapes.size();
        return path::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
    int calls = 0;
    std::size_t shapes_seen = 0;
};

ChartSpec bar_spec(std::vector<std::vector<double>> series) {
    ChartSpec spec;
    spec.type = ChartType::Bar;
    for (std::size_t i = 0; i < series.size(); ++i) {
        spec.series.push_back({"S" + std::to_string(i + 1), std::move(series[i]), {}});
    }
    spec.options.xaxis.categories = {"Q1", "Q2", "Q3"};
    return spec;
}

constexpr std::uint32_t kW = 200;
constexpr std::uint32_t kH = 108;

float zero_y(const OptionsChartScene& s) {
    const double t = (0.0 - s.value_min) / (s.value_max - s.value_min);
    return s.plot.bottom() - static_cast<float>(t) * s.plot.height;
}

bool has_code(const std::vector<ChartDiagnostic>& d, const char* code) {
    return std::ranges::any_of(d, [&](const ChartDiagnostic& x) { return x.code == code; });
}

void validation() {
    ChartSpec empty;
    auto d = validate_chart_options(empty);
    expect(has_code(d, "TESSERA_CHART_NO_SERIES") && has_chart_errors(d), "no series is an error");

    ChartSpec scatter_without_points = bar_spec({{1, 2, 3}});
    scatter_without_points.type = ChartType::Scatter;
    d = validate_chart_options(scatter_without_points);
    expect(has_code(d, "TESSERA_CHART_SERIES_DATA") &&
               has_code(d, "TESSERA_CHART_SERIES_EXTRA_DATA"),
           "scatter wants points and ignores data");
    expect(d.front().path == "series[0].points", "the diagnostic names the record path");

    ChartSpec bad = bar_spec({{1, 2, 3}});
    bad.options.yaxis.min = 5.0;
    bad.options.yaxis.max = 5.0;
    bad.options.xaxis.tick_amount = 1;
    bad.options.bar.column_width = 0.0f;
    bad.options.bar.group_gap = 2.0f;
    d = validate_chart_options(bad);
    expect(has_code(d, "TESSERA_CHART_AXIS_RANGE") && has_code(d, "TESSERA_CHART_TICK_AMOUNT") &&
               has_code(d, "TESSERA_CHART_BAR_WIDTH"),
           "bad axis, tick amount and bar width are errors");

    ChartSpec warn = bar_spec({{1, std::nan(""), 3}});
    warn.type = ChartType::Line;
    warn.options.bar.stacked = true;
    warn.options.xaxis.categories = {"a"};
    d = validate_chart_options(warn);
    expect(!has_chart_errors(d) && has_code(d, "TESSERA_CHART_NON_FINITE") &&
               has_code(d, "TESSERA_CHART_BAR_ON_NON_BAR") &&
               has_code(d, "TESSERA_CHART_CATEGORY_COUNT"),
           "gaps, plotOptions.bar on a line and a category mismatch are warnings only");

    expect(chart_type_from_name("donut") == ChartType::Donut &&
               chart_type_from_name("radar") == ChartType::Radar &&
               !chart_type_from_name("not-a-type") &&
               chart_type_name(ChartType::Bubble) == "bubble",
           "type names round-trip");
    expect(!has_chart_errors(validate_chart_options(bar_spec({{1, 2, 3}}))),
           "a good spec is clean");
}

void grouped_and_negative() {
    const OptionsChartScene s = build_options_chart_scene(bar_spec({{10, -5, 20}}), kW, kH);
    expect(s.bars.size() == 3 && !s.shapes.empty(), "three bars drawn");
    if (s.bars.size() != 3) {
        return;
    }
    expect(s.value_min < 0.0 && s.value_max >= 20.0, "the nice scale includes the negative and 20");
    const float zero = zero_y(s);
    expect(near(s.bars[0].rect.bottom(), zero, 0.01) && near(s.bars[2].rect.bottom(), zero, 0.01),
           "positive bars stand on the zero line");
    expect(near(s.bars[1].rect.y, zero, 0.01) && s.bars[1].rect.height > 0.0f,
           "a negative bar hangs below the zero line");
    expect(near(s.bars[2].rect.height / s.bars[0].rect.height, 2.0, 0.01),
           "heights are proportional");
    expect(s.bars[0].rect.x >= s.plot.x && s.bars[2].rect.right() <= s.plot.right(),
           "bars stay inside the plot");
}

void grouped_two_series() {
    const OptionsChartScene s = build_options_chart_scene(bar_spec({{1, 2, 3}, {3, 2, 1}}), kW, kH);
    expect(s.bars.size() == 6, "two series of three");
    expect(s.bars[0].category == 0 && s.bars[1].category == 0 && s.bars[0].series == 0 &&
               s.bars[1].series == 1 && s.bars[1].rect.x >= s.bars[0].rect.right() - 0.01f,
           "grouped bars sit side by side inside a category");
}

void stacked_and_full() {
    ChartSpec spec = bar_spec({{10, 20, 30}, {5, 10, 15}});
    spec.options.bar.stacked = true;
    OptionsChartScene s = build_options_chart_scene(spec, kW, kH);
    expect(s.bars.size() == 6 && s.value_max >= 45.0, "stacked domain covers the stack sums");
    expect(near(s.bars[1].rect.bottom(), s.bars[0].rect.y, 0.01),
           "the second segment sits on the first");
    expect(near(s.bars[0].rect.x, s.bars[1].rect.x, 0.01), "stacked segments share the column");

    spec.options.bar.stack_type = ChartStackType::Full;
    s = build_options_chart_scene(spec, kW, kH);
    expect(near(s.value_min, 0.0) && near(s.value_max, 1.0), "100% domain is 0..1");
    for (std::size_t c = 0; c < 3; ++c) {
        float total = 0.0f;
        for (const ChartBarRect& b : s.bars) {
            if (b.category == c) {
                total += b.rect.height;
            }
        }
        expect(near(total, s.plot.height, 0.05), "a 100% column fills the plot height");
    }
}

void horizontal() {
    ChartSpec spec = bar_spec({{10, -5, 20}});
    spec.options.bar.horizontal = true;
    const OptionsChartScene s = build_options_chart_scene(spec, kW, kH);
    expect(s.bars.size() == 3, "three horizontal bars");
    if (s.bars.size() != 3) {
        return;
    }
    const double t = (0.0 - s.value_min) / (s.value_max - s.value_min);
    const float zero = s.plot.x + static_cast<float>(t) * s.plot.width;
    expect(near(s.bars[0].rect.x, zero, 0.01) && near(s.bars[1].rect.right(), zero, 0.01),
           "horizontal bars grow from the zero line, negatives leftward");
    expect(s.bars[1].rect.y > s.bars[0].rect.y, "categories run top to bottom");
}

void scatter_and_bubble() {
    ChartSpec spec;
    spec.type = ChartType::Scatter;
    spec.series.push_back({"A", {}, {{1, 1}, {2, 4}, {3, 2}}});
    spec.series.push_back({"B", {}, {{4, 3}, {std::nan(""), 1}}});
    OptionsChartScene s = build_options_chart_scene(spec, kW, kH);
    expect(s.marks.size() == 4 && s.mark_series[3] == 1, "four finite points, series tracked");
    expect(std::ranges::all_of(s.marks,
                               [&](const ChartScatterMark& m) {
                                   return m.center.x >= s.plot.x && m.center.x <= s.plot.right() &&
                                          m.center.y >= s.plot.y && m.center.y <= s.plot.bottom() &&
                                          near(m.radius, 4.0);
                               }),
           "marks are inside the plot with the scatter radius");

    spec.type = ChartType::Bubble;
    spec.series[0].points = {{1, 1, 1.0}, {2, 4, 9.0}, {3, 2, 4.0}};
    spec.series[1].points = {{4, 3, 16.0}};
    s = build_options_chart_scene(spec, kW, kH);
    expect(s.marks.size() == 4, "bubbles drawn");
    expect(s.marks[1].radius > s.marks[0].radius && s.marks[3].radius > s.marks[1].radius,
           "a larger size draws a larger bubble");
}

void unsupported_and_small() {
    ChartSpec pie = bar_spec({{1, 2, 3}});
    pie.type = ChartType::Pie;
    expect(build_options_chart_scene(pie, kW, kH).shapes.empty(),
           "a pie is not drawn by this raster");
    expect(build_options_chart_scene(bar_spec({{1}}), 10, 10).shapes.empty(),
           "a tiny raster draws nothing");
    RecordingRasterizer rec;
    OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = pie;
    bool threw = false;
    try {
        OptionsChartRaster raster(rec, config);
    } catch (const std::invalid_argument& e) {
        threw = std::string(e.what()).find("TESSERA_CHART_TYPE_UNSUPPORTED") != std::string::npos;
    }
    expect(threw, "the raster refuses a pie with a named code");
}

void surface_flow() {
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    RecordingRasterizer rec;
    OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = bar_spec({{10, -5, 20}});
    auto surface = ChartSurface::make_options(*device, rec, config, "Sales by quarter");
    expect(surface->texture() != nullptr && surface->series_count() == 0,
           "an options surface has no ring");
    const ChartSurfaceUpdate first = surface->update();
    expect(first.changed && first.full && !first.failed && rec.calls == 1 && rec.shapes_seen >= 2,
           "the first update draws and uploads once");
    expect(!surface->update().changed && rec.calls == 1, "an unchanged spec redraws nothing");
    const ChartSurfaceAccessibility a = surface->accessibility();
    expect(a.role == "img" && a.label == "Sales by quarter", "the surface is a named img");
    expect(a.value.find("S1: Q1 10, Q2 -5, Q3 20") != std::string::npos &&
               a.value.find("bar chart") != std::string::npos,
           "per-point data is in the text alternative");

    ChartSpec next = bar_spec({{1, 2, 3}});
    std::vector<ChartDiagnostic> diagnostics;
    expect(surface->set_spec(next, &diagnostics) && surface->update().changed && rec.calls == 2,
           "a valid new spec redraws");
    ChartSpec bad = next;
    bad.options.yaxis.tick_amount = 99;
    expect(!surface->set_spec(bad, &diagnostics) &&
               has_code(diagnostics, "TESSERA_CHART_TICK_AMOUNT"),
           "a bad spec is refused with diagnostics");
    expect(!surface->update().changed, "a refused spec keeps the old image");
}

void describe_limits() {
    ChartSpec spec = bar_spec({std::vector<double>(300, 1.0)});
    spec.options.xaxis.categories.clear();
    const std::string text = describe_options_chart(spec);
    expect(text.find("and 100 more") != std::string::npos,
           "a long series is truncated with a count");
}

} // namespace

int main() {
    validation();
    grouped_and_negative();
    grouped_two_series();
    stacked_and_full();
    horizontal();
    scatter_and_bubble();
    unsupported_and_small();
    surface_flow();
    describe_limits();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("chart_options: ok");
    return 0;
}
