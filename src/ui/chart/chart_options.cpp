// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_options.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>

namespace tessera::ui::chart {
namespace {

constexpr std::array<std::pair<ChartType, std::string_view>, 7> kTypeNames{{
    {ChartType::Bar, "bar"},
    {ChartType::Line, "line"},
    {ChartType::Area, "area"},
    {ChartType::Scatter, "scatter"},
    {ChartType::Bubble, "bubble"},
    {ChartType::Pie, "pie"},
    {ChartType::Donut, "donut"},
}};

bool reads_points(ChartType type) noexcept {
    return type == ChartType::Scatter || type == ChartType::Bubble;
}

class Sink {
public:
    void error(std::string code, std::string path, std::string message) {
        out.push_back(
            {ChartDiagnosticSeverity::Error, std::move(code), std::move(path), std::move(message)});
    }
    void warning(std::string code, std::string path, std::string message) {
        out.push_back({ChartDiagnosticSeverity::Warning, std::move(code), std::move(path),
                       std::move(message)});
    }
    std::vector<ChartDiagnostic> out;
};

void check_series(const ChartSpec& spec, Sink& sink) {
    if (spec.series.empty()) {
        sink.error("TESSERA_CHART_NO_SERIES", "series", "a chart needs at least one series");
        return;
    }
    const bool points = reads_points(spec.type);
    std::size_t longest = 0;
    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        const ChartSeriesSpec& series = spec.series[s];
        const std::string at = std::format("series[{}]", s);
        const std::string needed = points ? "points" : "data";
        if ((points ? series.points.empty() : series.data.empty())) {
            sink.error("TESSERA_CHART_SERIES_DATA", at + "." + needed,
                       std::format("a {} chart reads {} and this series has none",
                                   chart_type_name(spec.type), needed));
        }
        if (points ? !series.data.empty() : !series.points.empty()) {
            sink.warning("TESSERA_CHART_SERIES_EXTRA_DATA", at + "." + (points ? "data" : "points"),
                         std::format("a {} chart ignores this field", chart_type_name(spec.type)));
        }
        longest = std::max(longest, series.data.size());
        const bool non_finite =
            std::ranges::any_of(series.data, [](double v) { return !std::isfinite(v); }) ||
            std::ranges::any_of(series.points, [](const ChartScatterPoint& p) {
                return !std::isfinite(p.x) || !std::isfinite(p.y);
            });
        if (non_finite) {
            sink.warning("TESSERA_CHART_NON_FINITE", at, "a non-finite value is drawn as a gap");
        }
        const bool negative = std::ranges::any_of(series.data, [](double v) { return v < 0.0; });
        if (negative && (spec.type == ChartType::Pie || spec.type == ChartType::Donut)) {
            sink.warning("TESSERA_CHART_PIE_SERIES", at + ".data",
                         "a negative value counts as zero in a pie or donut");
        }
    }
    const std::size_t categories = spec.options.xaxis.categories.size();
    if (!points && categories != 0 && longest != 0 && categories != longest) {
        sink.warning("TESSERA_CHART_CATEGORY_COUNT", "options.xaxis.categories",
                     std::format("{} categories for at most {} data points", categories, longest));
    }
}

void check_axis(const std::optional<double>& lo, const std::optional<double>& hi, int ticks,
                const std::string& path, Sink& sink) {
    for (const auto* bound : {&lo, &hi}) {
        if (bound->has_value() && !std::isfinite(**bound)) {
            sink.error("TESSERA_CHART_AXIS_RANGE", path, "an axis bound must be finite");
            return;
        }
    }
    if (lo.has_value() && hi.has_value() && !(*lo < *hi)) {
        sink.error("TESSERA_CHART_AXIS_RANGE", path, "min must be below max");
    }
    if (ticks < 2 || ticks > 20) {
        sink.error("TESSERA_CHART_TICK_AMOUNT", path + ".tick_amount",
                   "tick_amount must be between 2 and 20");
    }
}

void check_time(double ms, const char* field, Sink& sink) {
    if (!std::isfinite(ms) || ms < 0.0 || ms > kMaxChartAnimationMs) {
        sink.error("TESSERA_CHART_ANIMATION", std::string("options.animations.") + field,
                   std::format("an animation time is milliseconds between 0 and {:g}",
                               kMaxChartAnimationMs));
    }
}

void check_animations(const ChartAnimationOptions& a, Sink& sink) {
    check_time(a.speed_ms, "speed_ms", sink);
    check_time(a.delay_ms, "delay_ms", sink);
    check_time(a.gradually_delay_ms, "gradually_delay_ms", sink);
    check_time(a.dynamic_speed_ms, "dynamic_speed_ms", sink);
    check_time(a.hover_ms, "hover_ms", sink);
}

} // namespace

std::string_view chart_type_name(ChartType type) noexcept {
    for (const auto& [value, name] : kTypeNames) {
        if (value == type) {
            return name;
        }
    }
    return "bar";
}

std::optional<ChartType> chart_type_from_name(std::string_view name) noexcept {
    for (const auto& [value, text] : kTypeNames) {
        if (text == name) {
            return value;
        }
    }
    return std::nullopt;
}

std::vector<ChartDiagnostic> validate_chart_options(const ChartSpec& spec) {
    Sink sink;
    check_series(spec, sink);
    const ChartOptions& o = spec.options;
    check_axis(o.xaxis.min, o.xaxis.max, o.xaxis.tick_amount, "options.xaxis", sink);
    check_axis(o.yaxis.min, o.yaxis.max, o.yaxis.tick_amount, "options.yaxis", sink);
    const bool bar_options_set = o.bar.horizontal || o.bar.stacked;
    if (bar_options_set && spec.type != ChartType::Bar) {
        sink.warning(
            "TESSERA_CHART_BAR_ON_NON_BAR", "options.plotOptions.bar",
            std::format("plotOptions.bar is ignored by a {} chart", chart_type_name(spec.type)));
    }
    if (!(o.bar.column_width >= 1.0f && o.bar.column_width <= 100.0f)) {
        sink.error("TESSERA_CHART_BAR_WIDTH", "options.plotOptions.bar.column_width",
                   "column_width is a percent between 1 and 100");
    }
    if (!(o.bar.group_gap >= 0.0f && o.bar.group_gap <= 0.95f)) {
        sink.error("TESSERA_CHART_BAR_WIDTH", "options.plotOptions.bar.group_gap",
                   "group_gap is a fraction between 0 and 0.95");
    }
    check_animations(o.animations, sink);
    return std::move(sink.out);
}

bool has_chart_errors(const std::vector<ChartDiagnostic>& diagnostics) noexcept {
    return std::ranges::any_of(diagnostics, [](const ChartDiagnostic& d) {
        return d.severity == ChartDiagnosticSeverity::Error;
    });
}

} // namespace tessera::ui::chart
