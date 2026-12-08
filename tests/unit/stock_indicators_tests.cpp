// SPDX-License-Identifier: MIT
//
// Technical indicators against hand-computed series (formulas in stock_indicators.hpp).

#include "stock_test_support.hpp"
#include "tessera/ui/chart/stock_indicators.hpp"

#include <limits>

using namespace tessera::test::stock;

namespace {

constexpr double kTol = 1e-12;

bool is_nan(double v) {
    return std::isnan(v);
}

void test_sma() {
    const std::vector<double> v = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    const auto s = chart::stock_sma(v, 3);
    expect(s.size() == v.size() && is_nan(s[0]) && is_nan(s[1]), "stock_sma: warm-up is NaN");
    bool all = true;
    for (std::size_t i = 2; i < v.size(); ++i) {
        all = all && near(s[i], static_cast<double>(i), kTol); // mean of i-1, i, i+1 is i
    }
    expect(all, "stock_sma: the mean of the last three values");
    const std::vector<double> w = {10, 12, 11, 13, 15};
    const auto t = chart::stock_sma(w, 2);
    expect(is_nan(t[0]) && near(t[1], 11.0, kTol) && near(t[2], 11.5, kTol) &&
               near(t[4], 14.0, kTol),
           "stock_sma: period 2");
    expect(is_nan(chart::stock_sma(w, 0)[4]) && is_nan(chart::stock_sma(w, 6)[4]),
           "stock_sma: a bad period or a short input is all NaN");
}

void test_ema() {
    const std::vector<double> v = {10, 12, 11, 13, 15};
    const auto e = chart::stock_ema(v, 3);
    // Seed (10 + 12 + 11) / 3 = 11, k = 0.5: 0.5 * 13 + 0.5 * 11 = 12, then 0.5 * 15 + 0.5 * 12
    // = 13.5.
    expect(is_nan(e[0]) && is_nan(e[1]) && near(e[2], 11.0, kTol) && near(e[3], 12.0, kTol) &&
               near(e[4], 13.5, kTol),
           "stock_ema: seeded with the SMA, then k = 2 / (n + 1)");
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const std::vector<double> gap = {nan, 10, 12, 11, 13};
    const auto g = chart::stock_ema(gap, 3);
    expect(is_nan(g[0]) && is_nan(g[1]) && is_nan(g[2]) && near(g[3], 11.0, kTol) &&
               near(g[4], 12.0, kTol),
           "stock_ema: a leading gap delays the seed");
}

void test_bollinger() {
    // The textbook population example: mean 5, standard deviation 2.
    const std::vector<double> v = {2, 4, 4, 4, 5, 5, 7, 9};
    const auto b = chart::stock_bollinger(v, 8, 2.0);
    expect(is_nan(b.middle[6]) && near(b.middle[7], 5.0, kTol),
           "stock_bollinger: middle is the SMA");
    expect(near(b.upper[7], 9.0, kTol) && near(b.lower[7], 1.0, kTol),
           "stock_bollinger: bands at mean +- 2 population standard deviations");
    const auto narrow = chart::stock_bollinger(v, 8, 0.5);
    expect(near(narrow.upper[7], 6.0, kTol) && near(narrow.lower[7], 4.0, kTol),
           "stock_bollinger: the deviation multiplier scales the width");
    const std::vector<double> flat = {3, 3, 3};
    const auto f = chart::stock_bollinger(flat, 3);
    expect(near(f.upper[2], 3.0, kTol) && near(f.lower[2], 3.0, kTol),
           "stock_bollinger: a flat series has zero width");
}

void test_rsi() {
    const std::vector<double> v = {10, 11, 10, 12, 13, 12, 14};
    const auto r = chart::stock_rsi(v, 3);
    // Changes +1 -1 +2 +1 -1 +2. First averages over three changes: gain 1, loss 1/3, so
    // RSI = 100 * 1 / (1 + 1/3) = 75. Then Wilder smoothing (n - 1) / n.
    expect(is_nan(r[0]) && is_nan(r[1]) && is_nan(r[2]), "stock_rsi: warm-up is NaN");
    expect(near(r[3], 75.0, kTol), "stock_rsi: first value from the plain means");
    expect(near(r[4], 900.0 / 11.0, kTol), "stock_rsi: gain 1, loss 2/9");
    expect(near(r[5], 1800.0 / 31.0, kTol), "stock_rsi: gain 2/3, loss 13/27");
    expect(near(r[6], 4500.0 / 58.0, kTol), "stock_rsi: gain 10/9, loss 26/81");
    const std::vector<double> up = {1, 2, 3, 4, 5};
    expect(near(chart::stock_rsi(up, 3)[4], 100.0, kTol), "stock_rsi: no losses gives 100");
    const std::vector<double> flat = {4, 4, 4, 4, 4};
    expect(near(chart::stock_rsi(flat, 3)[4], 50.0, kTol), "stock_rsi: no movement gives 50");
    expect(is_nan(chart::stock_rsi(up, 5)[4]), "stock_rsi: needs period + 1 values");
}

void test_macd() {
    const std::vector<double> v = {1, 2, 4, 7, 11, 16};
    const auto m = chart::stock_macd(v, 2, 3, 2);
    // Fast EMA(2): 3/2, 19/6, 103/18, 499/54, 2227/162 from index 1. Slow EMA(3): 7/3, 14/3, 47/6,
    // 143/12 from index 2. Line = fast - slow from index 2; signal EMA(2) of the line, seeded with
    // the mean of its first two values, from index 3.
    expect(is_nan(m.line[1]) && near(m.line[2], 5.0 / 6.0, kTol) &&
               near(m.line[3], 19.0 / 18.0, kTol) && near(m.line[4], 38.0 / 27.0, kTol) &&
               near(m.line[5], 593.0 / 324.0, kTol),
           "stock_macd: line is EMA(fast) - EMA(slow)");
    expect(is_nan(m.signal[2]) && near(m.signal[3], 17.0 / 18.0, kTol) &&
               near(m.signal[4], 203.0 / 162.0, kTol) && near(m.signal[5], 398.0 / 243.0, kTol),
           "stock_macd: signal is the EMA of the line");
    expect(is_nan(m.histogram[2]) && near(m.histogram[3], 1.0 / 9.0, kTol) &&
               near(m.histogram[4], 25.0 / 162.0, kTol) &&
               near(m.histogram[5], 187.0 / 972.0, kTol),
           "stock_macd: histogram is line - signal");
    expect(is_nan(chart::stock_macd(v, 0, 3, 2).line[5]), "stock_macd: a bad period is all NaN");
}

void test_vwap() {
    std::vector<chart::StockBar> bars = {
        bar(utc(2026, 12, 7, 9), 9, 10, 8, 9, 100),     // typical 9
        bar(utc(2026, 12, 7, 10), 11, 12, 10, 11, 200), // typical 11
        bar(utc(2026, 12, 7, 11), 11, 14, 10, 12, 100), // typical 12
        bar(utc(2026, 12, 8, 9), 20, 21, 19, 20, 50),   // typical 20, next day
    };
    const auto v = chart::stock_vwap(bars);
    expect(near(v[0], 9.0, kTol) && near(v[1], 3100.0 / 300.0, kTol) &&
               near(v[2], 4300.0 / 400.0, kTol),
           "stock_vwap: cumulative typical price weighted by volume");
    expect(near(v[3], (4300.0 + 1000.0) / 450.0, kTol),
           "stock_vwap: without a zone it never restarts");
    const tessera::time::TimeZone zone = tessera::time::TimeZone::utc();
    const auto daily = chart::stock_vwap(bars, &zone);
    expect(near(daily[2], 4300.0 / 400.0, kTol) && near(daily[3], 20.0, kTol),
           "stock_vwap: a new local day restarts the running totals");
    bars[0].volume = 0;
    bars[0].open = 9;
    expect(near(chart::stock_vwap(bars)[1], 11.0, kTol),
           "stock_vwap: a zero-volume bar adds nothing");
    std::vector<chart::StockBar> none = {bar(utc(2026, 12, 7), 1, 2, 0, 1, 0)};
    expect(is_nan(chart::stock_vwap(none)[0]), "stock_vwap: no volume yet is NaN");
}

} // namespace

int main() {
    test_sma();
    test_ema();
    test_bollinger();
    test_rsi();
    test_macd();
    test_vwap();
    return g_failures == 0 ? 0 : 1;
}
