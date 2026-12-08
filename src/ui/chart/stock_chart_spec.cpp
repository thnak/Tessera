// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/stock_chart.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace tessera::ui::chart {
namespace {

constexpr int kMaxIndicatorPeriod = 500;

ChartDiagnostic make(ChartDiagnosticSeverity severity, const char* code, std::string path,
                     std::string message) {
    return {severity, code, std::move(path), std::move(message)};
}

ChartDiagnostic error(const char* code, std::string path, std::string message) {
    return make(ChartDiagnosticSeverity::Error, code, std::move(path), std::move(message));
}

bool period_ok(int p) noexcept {
    return p >= 1 && p <= kMaxIndicatorPeriod;
}

// How many bars an indicator needs before its first value.
std::size_t warm_up(const StockIndicatorSpec& s) noexcept {
    switch (s.kind) {
    case StockIndicatorKind::Rsi:
        return static_cast<std::size_t>(s.period) + 1;
    case StockIndicatorKind::Macd:
        return static_cast<std::size_t>(s.slow_period + s.signal_period - 1);
    case StockIndicatorKind::Vwap:
        return 1;
    default:
        return static_cast<std::size_t>(s.period);
    }
}

void validate_bars(const StockChartSpec& spec, std::vector<ChartDiagnostic>& out) {
    if (spec.bars.empty()) {
        out.push_back(error("TESSERA_CHART_STOCK_NO_BARS", "bars", "the chart has no bar"));
        return;
    }
    bool order = false;
    bool ohlc = false;
    bool volume = false;
    for (std::size_t i = 0; i < spec.bars.size(); ++i) {
        const StockBar& bar = spec.bars[i];
        const std::string at = "bars[" + std::to_string(i) + "]";
        if (!order && i > 0 && !(bar.time > spec.bars[i - 1].time)) {
            order = true;
            out.push_back(error("TESSERA_CHART_STOCK_BAR_ORDER", at + ".time",
                                "bar times must be strictly increasing"));
        }
        if (!ohlc && !stock_bar_valid(bar)) {
            ohlc = true;
            out.push_back(error("TESSERA_CHART_STOCK_BAR_OHLC", at,
                                "prices must be finite with low <= open, close <= high"));
        }
        if (!volume && (!std::isfinite(bar.volume) || bar.volume < 0.0)) {
            volume = true;
            out.push_back(make(ChartDiagnosticSeverity::Warning, "TESSERA_CHART_STOCK_VOLUME",
                               at + ".volume", "a negative or non-finite volume is drawn as none"));
        }
    }
}

void validate_indicators(const StockChartSpec& spec, std::vector<ChartDiagnostic>& out) {
    for (std::size_t i = 0; i < spec.indicators.size(); ++i) {
        const StockIndicatorSpec r = stock_indicator_resolved(spec.indicators[i]);
        const std::string at = "indicators[" + std::to_string(i) + "]";
        const bool needs_period = r.kind != StockIndicatorKind::Vwap;
        bool bad = needs_period && !period_ok(r.period);
        if (r.kind == StockIndicatorKind::Macd) {
            bad = bad || !period_ok(r.slow_period) || !period_ok(r.signal_period) ||
                  r.period >= r.slow_period;
        }
        if (r.kind == StockIndicatorKind::Bollinger) {
            bad = bad || !std::isfinite(r.deviations) || r.deviations < 0.0 || r.deviations > 10.0;
        }
        if (bad) {
            out.push_back(error("TESSERA_CHART_STOCK_INDICATOR", at,
                                "periods are 1 to 500 (MACD fast below slow), deviations 0 to 10"));
        } else if (!spec.bars.empty() && warm_up(r) > spec.bars.size()) {
            out.push_back(make(ChartDiagnosticSeverity::Warning, "TESSERA_CHART_STOCK_INDICATOR",
                               at, "the indicator needs more bars than the chart has"));
        }
    }
}

void validate_options(const StockChartSpec& spec, std::vector<ChartDiagnostic>& out) {
    const StockChartOptions& o = spec.options;
    if (o.log_scale) {
        const bool low = std::ranges::any_of(
            spec.bars, [](const StockBar& b) { return std::isfinite(b.low) && b.low <= 0.0; });
        if (low || (o.yaxis.min && *o.yaxis.min <= 0.0) || (o.yaxis.max && *o.yaxis.max <= 0.0)) {
            out.push_back(error("TESSERA_CHART_STOCK_LOG_SCALE", "options.log_scale",
                                "a log price axis needs every price and bound above 0"));
        }
    }
    if (o.x_mode == StockXMode::Business) {
        bool ordered = !spec.bars.empty();
        for (std::size_t i = 1; i < spec.bars.size(); ++i) {
            ordered = ordered && spec.bars[i].time > spec.bars[i - 1].time;
        }
        if (!stock_calendar_valid(o.calendar)) {
            out.push_back(error("TESSERA_CHART_STOCK_CALENDAR", "options.calendar",
                                "sessions must be sorted, inside the day, and at least one"));
        } else if (ordered) {
            const auto scale =
                StockBusinessScale::make(o.calendar, spec.bars.front().time, spec.bars.back().time);
            if (!scale) {
                out.push_back(
                    error("TESSERA_CHART_STOCK_CALENDAR", "options.calendar",
                          scale.error() == StockScaleError::TooManyDays
                              ? "the data spans more local days than a business axis allows"
                              : "the calendar has no trading time in the data range"));
            }
        }
    }
    if (!(o.body_width >= 0.1f && o.body_width <= 1.0f)) {
        out.push_back(error("TESSERA_CHART_STOCK_BODY_WIDTH", "options.body_width",
                            "body_width must be within 0.1..1"));
    }
    if (!(o.volume_height >= 0.05f && o.volume_height <= 0.3f)) {
        out.push_back(error("TESSERA_CHART_STOCK_PANE", "options.volume_height",
                            "volume_height must be within 0.05..0.3"));
    }
    const bool finite_min = !o.yaxis.min || std::isfinite(*o.yaxis.min);
    const bool finite_max = !o.yaxis.max || std::isfinite(*o.yaxis.max);
    const bool ordered = !o.yaxis.min || !o.yaxis.max || *o.yaxis.min < *o.yaxis.max;
    if (!finite_min || !finite_max || !ordered) {
        out.push_back(error("TESSERA_CHART_STOCK_AXIS", "options.yaxis",
                            "forced price bounds must be finite with min below max"));
    }
    if (o.yaxis.tick_amount < 2 || o.yaxis.tick_amount > 20) {
        out.push_back(error("TESSERA_CHART_STOCK_AXIS", "options.yaxis.tick_amount",
                            "tick_amount must be within 2..20"));
    }
    if (o.time_tick_amount < 2 || o.time_tick_amount > 20) {
        out.push_back(error("TESSERA_CHART_STOCK_AXIS", "options.time_tick_amount",
                            "time_tick_amount must be within 2..20"));
    }
}

} // namespace

StockIndicatorSpec stock_indicator_resolved(StockIndicatorSpec spec) noexcept {
    switch (spec.kind) {
    case StockIndicatorKind::Rsi:
        spec.period = spec.period == 0 ? 14 : spec.period;
        break;
    case StockIndicatorKind::Macd:
        spec.period = spec.period == 0 ? 12 : spec.period;
        spec.slow_period = spec.slow_period == 0 ? 26 : spec.slow_period;
        spec.signal_period = spec.signal_period == 0 ? 9 : spec.signal_period;
        break;
    case StockIndicatorKind::Vwap:
        break;
    default:
        spec.period = spec.period == 0 ? 20 : spec.period;
        break;
    }
    return spec;
}

std::vector<ChartDiagnostic> validate_stock_chart(const StockChartSpec& spec) {
    std::vector<ChartDiagnostic> out;
    validate_bars(spec, out);
    validate_indicators(spec, out);
    validate_options(spec, out);
    return out;
}

StockChartPalette stock_chart_palette(const StockChartOptions& options) {
    const bool dark = options.theme.mode == ChartThemeMode::Dark;
    StockChartPalette p;
    p.up = options.up_color.value_or(dark ? path::Rgba8{52, 199, 129, 255}
                                          : path::Rgba8{22, 148, 94, 255});
    p.down = options.down_color.value_or(dark ? path::Rgba8{240, 98, 98, 255}
                                              : path::Rgba8{208, 58, 58, 255});
    p.grid = dark ? path::Rgba8{45, 52, 64, 255} : path::Rgba8{225, 228, 233, 255};
    p.axis = dark ? path::Rgba8{130, 138, 150, 255} : path::Rgba8{120, 128, 140, 255};
    p.indicators = dark ? std::vector<path::Rgba8>{{96, 165, 250, 255},  {251, 164, 70, 255},
                                                   {192, 132, 252, 255}, {45, 212, 191, 255},
                                                   {250, 204, 21, 255},  {244, 114, 182, 255}}
                        : std::vector<path::Rgba8>{{52, 101, 164, 255}, {214, 118, 26, 255},
                                                   {132, 60, 168, 255}, {22, 140, 150, 255},
                                                   {176, 136, 12, 255}, {190, 40, 120, 255}};
    return p;
}

} // namespace tessera::ui::chart
