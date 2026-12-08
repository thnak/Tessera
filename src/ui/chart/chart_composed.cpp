// SPDX-License-Identifier: MIT
//
// The composed chart's vocabulary: which specs are composed, which kind and axis a series has, the
// composition diagnostics and the monochrome ramp.

#include "tessera/ui/chart/chart_composed.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>

namespace tessera::ui::chart {
namespace {

bool category_type(ChartType t) noexcept {
    return t == ChartType::Bar || t == ChartType::Line || t == ChartType::Area;
}

bool composable_kind(ChartType t) noexcept {
    return category_type(t);
}

void add(std::vector<ChartDiagnostic>& out, ChartDiagnosticSeverity severity, const char* code,
         std::string path, std::string message) {
    out.push_back({severity, code, std::move(path), std::move(message)});
}

bool axis_extras(const ChartYAxisOptions& y) noexcept {
    return y.scale != ChartAxisScale::Linear || y.reversed || y.opposite;
}

void check_log(const ChartYAxisOptions& y, const std::string& path,
               std::vector<ChartDiagnostic>& out) {
    if (y.scale != ChartAxisScale::Log) {
        return;
    }
    if (!(std::isfinite(y.log_base) && y.log_base > 1.0 && y.log_base <= 1e6)) {
        add(out, ChartDiagnosticSeverity::Error, "TESSERA_CHART_AXIS_LOG", path + ".log_base",
            "log_base is a number above 1 and at most 1e6");
    }
    if ((y.min && !(*y.min > 0.0)) || (y.max && !(*y.max > 0.0))) {
        add(out, ChartDiagnosticSeverity::Error, "TESSERA_CHART_AXIS_LOG", path,
            "a logarithmic axis needs forced bounds above 0");
    }
}

} // namespace

bool chart_is_composed(const ChartSpec& spec) noexcept {
    if (!category_type(spec.type)) {
        return false;
    }
    const ChartOptions& o = spec.options;
    if (!o.extra_yaxes.empty() || axis_extras(o.yaxis) || o.xaxis.reversed || o.xaxis.opposite ||
        o.xaxis.tick_placement != ChartTickPlacement::Between || o.bar.distributed ||
        !o.fill.colors.empty() || !o.fill.opacities.empty() || o.area_stacked) {
        return true;
    }
    return std::ranges::any_of(spec.series, [&](const ChartSeriesSpec& s) {
        return (s.type && composable_kind(*s.type) && *s.type != spec.type) || s.y_axis != 0 ||
               !s.point_colors.empty();
    });
}

ChartSeriesKind chart_series_kind(const ChartSpec& spec, std::size_t series) noexcept {
    ChartType t = spec.type;
    if (series < spec.series.size() && spec.series[series].type &&
        composable_kind(*spec.series[series].type)) {
        t = *spec.series[series].type;
    }
    switch (t) {
    case ChartType::Bar:
        return ChartSeriesKind::Bar;
    case ChartType::Area:
        return ChartSeriesKind::Area;
    default:
        return ChartSeriesKind::Line;
    }
}

bool chart_has_kind(const ChartSpec& spec, ChartSeriesKind kind) noexcept {
    if (spec.series.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < spec.series.size(); ++i) {
        if (chart_series_kind(spec, i) == kind) {
            return true;
        }
    }
    return false;
}

std::size_t chart_axis_count(const ChartSpec& spec) noexcept {
    return 1 + spec.options.extra_yaxes.size();
}

std::size_t chart_series_axis(const ChartSpec& spec, std::size_t series) noexcept {
    const std::size_t axis = series < spec.series.size() ? spec.series[series].y_axis : 0;
    return axis < chart_axis_count(spec) ? axis : 0;
}

const ChartYAxisOptions& chart_y_axis_options(const ChartSpec& spec, std::size_t axis) noexcept {
    return axis >= 1 && axis - 1 < spec.options.extra_yaxes.size()
               ? spec.options.extra_yaxes[axis - 1]
               : spec.options.yaxis;
}

void validate_chart_composition(const ChartSpec& spec, std::vector<ChartDiagnostic>& out) {
    const ChartOptions& o = spec.options;
    using Sev = ChartDiagnosticSeverity;
    const std::size_t axes = chart_axis_count(spec);
    const bool composable = category_type(spec.type);
    bool bars = false;
    for (std::size_t i = 0; i < spec.series.size(); ++i) {
        const ChartSeriesSpec& s = spec.series[i];
        const std::string path = std::format("series[{}]", i);
        if (s.type && !composable_kind(*s.type)) {
            add(out, composable ? Sev::Error : Sev::Warning, "TESSERA_CHART_SERIES_TYPE",
                path + ".type",
                composable ? "a series type is bar, line or area"
                           : "series types are only read by bar, line and area charts");
        } else if (s.type && !composable) {
            add(out, Sev::Warning, "TESSERA_CHART_SERIES_TYPE", path + ".type",
                "series types are only read by bar, line and area charts");
        }
        if (s.y_axis >= axes) {
            add(out, Sev::Error, "TESSERA_CHART_Y_AXIS_INDEX", path + ".y_axis",
                std::format("y_axis {} names an axis that does not exist ({} axes)", s.y_axis,
                            axes));
        }
        if (s.point_colors.size() > s.data.size() && !s.data.empty()) {
            add(out, Sev::Warning, "TESSERA_CHART_POINT_COLORS", path + ".point_colors",
                "more point colours than data points; the extra colours are ignored");
        }
        bars = bars || (composable && chart_series_kind(spec, i) == ChartSeriesKind::Bar);
        const std::size_t axis = s.y_axis < axes ? s.y_axis : 0;
        if (composable && chart_y_axis_options(spec, axis).scale == ChartAxisScale::Log &&
            std::ranges::any_of(s.data, [](double v) { return std::isfinite(v) && !(v > 0.0); })) {
            add(out, Sev::Warning, "TESSERA_CHART_LOG_NON_POSITIVE", path + ".data",
                "values at or below 0 cannot be drawn on a logarithmic axis; they are gaps");
        }
    }
    check_log(o.yaxis, "options.yaxis", out);
    for (std::size_t i = 0; i < o.extra_yaxes.size(); ++i) {
        const ChartYAxisOptions& y = o.extra_yaxes[i];
        const std::string path = std::format("options.extra_yaxes[{}]", i);
        check_log(y, path, out);
        if ((y.min && !std::isfinite(*y.min)) || (y.max && !std::isfinite(*y.max)) ||
            (y.min && y.max && !(*y.min < *y.max))) {
            add(out, Sev::Error, "TESSERA_CHART_AXIS_RANGE", path,
                "a forced min must be a finite number below a finite max");
        }
        if (y.tick_amount < 2 || y.tick_amount > 20) {
            add(out, Sev::Error, "TESSERA_CHART_TICK_AMOUNT", path + ".tick_amount",
                "tick_amount is between 2 and 20");
        }
    }
    const ChartMonochromeOptions& m = o.theme.monochrome;
    if (m.enabled && (m.steps < 2 || m.steps > kMaxMonochromeSteps || !std::isfinite(m.intensity) ||
                      m.intensity < 0.0f || m.intensity > 1.0f)) {
        add(out, Sev::Error, "TESSERA_CHART_MONOCHROME", "options.theme.monochrome",
            "monochrome steps are 2..24 and intensity is between 0 and 1");
    }
    for (const float v : o.fill.opacities) {
        if (!(std::isfinite(v) && v >= 0.0f && v <= 1.0f)) {
            add(out, Sev::Error, "TESSERA_CHART_FILL", "options.fill.opacities",
                "fill opacities are between 0 and 1");
            break;
        }
    }
    if (!composable) {
        bool any = !o.extra_yaxes.empty() || axis_extras(o.yaxis) || o.xaxis.reversed ||
                   o.xaxis.opposite || o.xaxis.tick_placement != ChartTickPlacement::Between;
        if (any) {
            add(out, Sev::Warning, "TESSERA_CHART_AXIS_IGNORED", "options.xaxis",
                "log, reversed, opposite and extra axes are drawn by bar, line and area charts");
        }
        return;
    }
    bool all_bars = !spec.series.empty();
    for (std::size_t i = 0; i < spec.series.size(); ++i) {
        all_bars = all_bars && chart_series_kind(spec, i) == ChartSeriesKind::Bar;
    }
    const bool horizontal = o.bar.horizontal && all_bars;
    const bool full = o.bar.stacked && o.bar.stack_type == ChartStackType::Full;
    if (horizontal && (!o.extra_yaxes.empty() || o.yaxis.opposite || o.xaxis.opposite)) {
        add(out, Sev::Warning, "TESSERA_CHART_AXIS_IGNORED", "options.yaxis",
            "opposite and extra axes are not drawn under horizontal bars");
    }
    if (bars && o.xaxis.tick_placement == ChartTickPlacement::On) {
        add(out, Sev::Warning, "TESSERA_CHART_AXIS_IGNORED", "options.xaxis.tick_placement",
            "bars keep their category bands; tick placement On applies to line and area only");
    }
    if (full && std::ranges::any_of(spec.series, [&](const ChartSeriesSpec& s) {
            return chart_y_axis_options(spec, s.y_axis < axes ? s.y_axis : 0).scale ==
                   ChartAxisScale::Log;
        })) {
        add(out, Sev::Warning, "TESSERA_CHART_AXIS_IGNORED", "options.yaxis.scale",
            "a 100% stack is drawn on a linear axis");
    }
}

std::vector<rendering::path::Rgba8> chart_monochrome_ramp(const ChartMonochromeOptions& options,
                                                          rendering::path::Rgba8 fallback) {
    const int steps = std::clamp(options.steps, 2, kMaxMonochromeSteps);
    const rendering::path::Rgba8 base = options.color.value_or(fallback);
    const double target = options.shade_to_light ? 255.0 : 0.0;
    const double intensity = std::clamp(static_cast<double>(options.intensity), 0.0, 1.0);
    std::vector<rendering::path::Rgba8> ramp;
    ramp.reserve(static_cast<std::size_t>(steps));
    const auto mix = [&](std::uint8_t c, double f) {
        return static_cast<std::uint8_t>(
            std::lround(static_cast<double>(c) + (target - static_cast<double>(c)) * f));
    };
    for (int i = 0; i < steps; ++i) {
        const double f = intensity * static_cast<double>(i) / static_cast<double>(steps - 1);
        ramp.push_back({mix(base.r, f), mix(base.g, f), mix(base.b, f), base.a});
    }
    return ramp;
}

} // namespace tessera::ui::chart
