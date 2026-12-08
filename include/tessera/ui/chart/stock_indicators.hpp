// SPDX-License-Identifier: MIT
//
// StockChart technical indicators (docs/design/chart-companion-types.md section 2): pure,
// deterministic functions over a price series. Each result has the length of its input; the
// indices before an indicator has enough data (the warm-up) are NaN, which the drawing code reads
// as a gap. The formulas are the textbook definitions:
//
//   SMA(n)       mean of the last n values.
//   EMA(n)       k = 2 / (n + 1); the first value is the SMA of the first n values, then
//                ema = k * x + (1 - k) * previous.
//   Bollinger    middle = SMA(n); sigma = population standard deviation (divide by n) of the same
//                window; upper = middle + m * sigma, lower = middle - m * sigma.
//   RSI(n)       Wilder smoothing. gain and loss are the positive and negative parts of the change
//                from the previous value. The first averages are the means of the first n gains and
//                losses; then avg = (previous * (n - 1) + current) / n. RSI = 100 * G / (G + L),
//                100 when L is 0 and G is above 0, and 50 when both are 0.
//   MACD(f,s,g)  line = EMA(f) - EMA(s); signal = EMA(g) of the line (seeded with the mean of its
//                first g values); histogram = line - signal.
//   VWAP         running sum(typical * volume) / sum(volume), typical = (high + low + close) / 3,
//                restarted when the local calendar day changes if a zone is given.
//
// A parameter below 1, or an input too short for the window, gives an all-NaN result. A non-finite
// input value is a gap: SMA and Bollinger windows that contain it are NaN, the EMA family skips it,
// and RSI is NaN from there on (the drawing code only passes validated bars).

#pragma once

#include "tessera/time/time_zone.hpp"
#include "tessera/ui/chart/stock_candles.hpp"

#include <span>
#include <vector>

namespace tessera::ui::chart {

[[nodiscard]] std::vector<double> stock_closes(std::span<const StockBar> bars);

[[nodiscard]] std::vector<double> stock_sma(std::span<const double> values, int period);
[[nodiscard]] std::vector<double> stock_ema(std::span<const double> values, int period);

struct StockBollinger {
    std::vector<double> upper;
    std::vector<double> middle;
    std::vector<double> lower;
};
[[nodiscard]] StockBollinger stock_bollinger(std::span<const double> values, int period,
                                             double deviations = 2.0);

[[nodiscard]] std::vector<double> stock_rsi(std::span<const double> values, int period = 14);

struct StockMacd {
    std::vector<double> line;
    std::vector<double> signal;
    std::vector<double> histogram;
};
[[nodiscard]] StockMacd stock_macd(std::span<const double> values, int fast = 12, int slow = 26,
                                   int signal = 9);

// `session_zone` null: one running total over the whole series.
[[nodiscard]] std::vector<double> stock_vwap(std::span<const StockBar> bars,
                                             const tessera::time::TimeZone* session_zone = nullptr);

} // namespace tessera::ui::chart
