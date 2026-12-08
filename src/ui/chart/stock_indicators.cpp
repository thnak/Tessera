// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/stock_indicators.hpp"

#include <cmath>
#include <limits>

namespace tessera::ui::chart {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

std::vector<double> nan_series(std::size_t n) {
    return std::vector<double>(n, kNaN);
}

// The EMA of `values` from the first run of `period` finite values; `out` already sized.
void ema_into(std::span<const double> values, int period, std::vector<double>& out) {
    const double k = 2.0 / (static_cast<double>(period) + 1.0);
    std::size_t run = 0;
    double sum = 0.0;
    bool seeded = false;
    double prev = 0.0;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double x = values[i];
        if (!std::isfinite(x)) {
            if (!seeded) {
                run = 0;
                sum = 0.0;
            }
            continue;
        }
        if (!seeded) {
            sum += x;
            if (++run == static_cast<std::size_t>(period)) {
                prev = sum / static_cast<double>(period);
                out[i] = prev;
                seeded = true;
            }
            continue;
        }
        prev = k * x + (1.0 - k) * prev;
        out[i] = prev;
    }
}

} // namespace

std::vector<double> stock_closes(std::span<const StockBar> bars) {
    std::vector<double> out;
    out.reserve(bars.size());
    for (const StockBar& bar : bars) {
        out.push_back(bar.close);
    }
    return out;
}

std::vector<double> stock_sma(std::span<const double> values, int period) {
    std::vector<double> out = nan_series(values.size());
    if (period < 1) {
        return out;
    }
    const auto n = static_cast<std::size_t>(period);
    for (std::size_t i = n; i <= values.size(); ++i) {
        double sum = 0.0;
        for (std::size_t j = i - n; j < i; ++j) {
            sum += values[j];
        }
        out[i - 1] = sum / static_cast<double>(n);
    }
    return out;
}

std::vector<double> stock_ema(std::span<const double> values, int period) {
    std::vector<double> out = nan_series(values.size());
    if (period >= 1) {
        ema_into(values, period, out);
    }
    return out;
}

StockBollinger stock_bollinger(std::span<const double> values, int period, double deviations) {
    StockBollinger out;
    out.middle = stock_sma(values, period);
    out.upper = nan_series(values.size());
    out.lower = nan_series(values.size());
    if (period < 1) {
        return out;
    }
    const auto n = static_cast<std::size_t>(period);
    for (std::size_t i = n; i <= values.size(); ++i) {
        const double mean = out.middle[i - 1];
        double square = 0.0;
        for (std::size_t j = i - n; j < i; ++j) {
            const double d = values[j] - mean;
            square += d * d;
        }
        const double sigma = std::sqrt(square / static_cast<double>(n));
        out.upper[i - 1] = mean + deviations * sigma;
        out.lower[i - 1] = mean - deviations * sigma;
    }
    return out;
}

std::vector<double> stock_rsi(std::span<const double> values, int period) {
    std::vector<double> out = nan_series(values.size());
    if (period < 1 || values.size() <= static_cast<std::size_t>(period)) {
        return out;
    }
    const auto n = static_cast<std::size_t>(period);
    const double nd = static_cast<double>(period);
    double gain = 0.0;
    double loss = 0.0;
    for (std::size_t i = 1; i < values.size(); ++i) {
        const double change = values[i] - values[i - 1];
        const double g = change > 0.0 ? change : 0.0;
        const double l = change < 0.0 ? -change : 0.0;
        if (i <= n) {
            gain += g;
            loss += l;
            if (i < n) {
                continue;
            }
            gain /= nd;
            loss /= nd;
        } else {
            gain = (gain * (nd - 1.0) + g) / nd;
            loss = (loss * (nd - 1.0) + l) / nd;
        }
        if (loss == 0.0) {
            out[i] = gain > 0.0 ? 100.0 : 50.0;
        } else {
            out[i] = 100.0 * gain / (gain + loss);
        }
    }
    return out;
}

StockMacd stock_macd(std::span<const double> values, int fast, int slow, int signal) {
    StockMacd out;
    out.line = nan_series(values.size());
    out.signal = nan_series(values.size());
    out.histogram = nan_series(values.size());
    if (fast < 1 || slow < 1 || signal < 1) {
        return out;
    }
    const std::vector<double> f = stock_ema(values, fast);
    const std::vector<double> s = stock_ema(values, slow);
    for (std::size_t i = 0; i < values.size(); ++i) {
        out.line[i] = f[i] - s[i]; // NaN while either is warming up
    }
    ema_into(out.line, signal, out.signal);
    for (std::size_t i = 0; i < values.size(); ++i) {
        out.histogram[i] = out.line[i] - out.signal[i];
    }
    return out;
}

std::vector<double> stock_vwap(std::span<const StockBar> bars,
                               const tessera::time::TimeZone* session_zone) {
    std::vector<double> out = nan_series(bars.size());
    double price_volume = 0.0;
    double volume = 0.0;
    std::int64_t day = 0;
    for (std::size_t i = 0; i < bars.size(); ++i) {
        const StockBar& bar = bars[i];
        if (session_zone != nullptr) {
            const auto local = session_zone->to_local(bar.time);
            const std::int64_t d =
                local ? local->date().days_since_epoch()
                      : tessera::time::floor_div(bar.time.micros(), tessera::time::kMicrosPerDay);
            if (i == 0 || d != day) {
                price_volume = 0.0;
                volume = 0.0;
            }
            day = d;
        }
        if (!stock_bar_valid(bar) || !std::isfinite(bar.volume) || bar.volume < 0.0) {
            continue;
        }
        price_volume += (bar.high + bar.low + bar.close) / 3.0 * bar.volume;
        volume += bar.volume;
        if (volume > 0.0) {
            out[i] = price_volume / volume;
        }
    }
    return out;
}

} // namespace tessera::ui::chart
