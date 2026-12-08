// SPDX-License-Identifier: MIT
//
// Nice axis scales and UTC time ticks for the options-object chart API.

#include "tessera/ui/chart/chart_scale.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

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

using namespace tessera::ui::chart;

void linear_cases() {
    const ChartNiceScale zero_hundred = chart_nice_scale(0.0, 100.0, 6);
    expect(near(zero_hundred.min, 0.0) && near(zero_hundred.max, 100.0) &&
               near(zero_hundred.step, 20.0) && zero_hundred.count == 6,
           "0..100 target 6 -> step 20, 6 ticks");

    const ChartNiceScale negative = chart_nice_scale(-3.0, 7.0, 6);
    expect(near(negative.min, -4.0) && near(negative.max, 8.0) && near(negative.step, 2.0) &&
               negative.count == 7,
           "-3..7 target 6 -> -4..8 step 2");
    const std::vector<double> ticks = chart_nice_ticks(negative);
    expect(ticks.size() == 7 && near(ticks.front(), -4.0) && near(ticks[2], 0.0) &&
               near(ticks.back(), 8.0),
           "ticks pass through zero exactly");

    const ChartNiceScale offset = chart_nice_scale(1003.0, 1047.0, 5);
    expect(near(offset.min, 1000.0) && near(offset.max, 1050.0) && near(offset.step, 10.0) &&
               offset.count == 6,
           "non-zero origin 1003..1047 -> 1000..1050 step 10");

    const ChartNiceScale fraction = chart_nice_scale(0.0, 1.0, 6);
    expect(near(fraction.step, 0.2) && fraction.count == 6, "0..1 -> step 0.2");

    expect(near(chart_nice_scale(3.0, 9.0, 6, true).min, 0.0), "include_zero reaches 0");
    expect(near(chart_nice_scale(-9.0, -3.0, 6, true).max, 0.0), "include_zero reaches 0 above");

    const ChartNiceScale swapped = chart_nice_scale(7.0, -3.0, 6);
    expect(near(swapped.min, negative.min) && near(swapped.max, negative.max),
           "swapped extent equals the ordered one");

    const ChartNiceScale flat = chart_nice_scale(5.0, 5.0, 6);
    expect(flat.min < 5.0 && flat.max > 5.0 && flat.count >= 2, "a flat extent is widened");
    const ChartNiceScale flat_zero = chart_nice_scale(0.0, 0.0, 6);
    expect(flat_zero.min < 0.0 && flat_zero.max > 0.0, "a flat zero extent is widened");

    const ChartNiceScale bad = chart_nice_scale(0.0, std::nan(""), 6);
    expect(near(bad.min, 0.0) && near(bad.max, 1.0), "non-finite input -> the unit scale");

    const ChartNiceScale a = chart_nice_scale(-1.3, 8.7, 6);
    const ChartNiceScale b = chart_nice_scale(-1.3, 8.7, 6);
    expect(a.min == b.min && a.max == b.max && a.step == b.step && a.count == b.count,
           "deterministic");
}

void linear_sweep_covers_data() {
    const double lows[] = {-1000.0, -7.3, -0.002, 0.0, 0.4, 13.0, 99999.0};
    const double spans[] = {0.001, 0.5, 3.0, 87.0, 12345.0};
    for (const double lo : lows) {
        for (const double span : spans) {
            for (const int target : {2, 4, 6, 10}) {
                const ChartNiceScale s = chart_nice_scale(lo, lo + span, target);
                const bool covers = s.min <= lo + 1e-9 * span && s.max >= lo + span - 1e-9 * span;
                expect(covers, "the scale covers the data");
                expect(s.count >= 2 && s.count <= target + 4, "tick count near the target");
            }
        }
    }
}

void time_fixed_steps() {
    ChartTimeTicks t = chart_time_ticks(0, 60, 6);
    expect(t.step_seconds == 15 && t.step_months == 0 && t.ticks.size() == 5 &&
               t.ticks.front() == 0 && t.ticks.back() == 60,
           "0..60 s -> 15 s steps");

    t = chart_time_ticks(1, 61, 6);
    expect(t.ticks.size() == 4 && t.ticks.front() == 15 && t.ticks.back() == 60,
           "ticks start at the first aligned second inside the range");

    t = chart_time_ticks(-100, -40, 6);
    expect(t.ticks.size() == 4 && t.ticks.front() == -90 && t.ticks.back() == -45,
           "negative epoch seconds align by floor");

    t = chart_time_ticks(0, 86400, 6);
    expect(t.step_seconds == 21600 && t.ticks.size() == 5, "one day -> 6 h steps");

    t = chart_time_ticks(42, 42, 6);
    expect(t.ticks.size() == 1 && t.ticks[0] == 42, "a single instant is one tick");

    t = chart_time_ticks(60, 0, 6);
    expect(t.ticks.size() == 5 && t.ticks.front() == 0, "swapped range equals the ordered one");
}

void time_calendar_steps() {
    ChartTimeTicks t = chart_time_ticks(1704067200, 1735689600, 6); // 2024-01-01 .. 2025-01-01
    expect(t.step_months == 3 && t.step_seconds == 0 && t.ticks.size() == 5,
           "one year -> quarterly ticks");
    expect(t.ticks.size() == 5 && t.ticks[0] == 1704067200 && t.ticks[1] == 1711929600 &&
               t.ticks[2] == 1719792000 && t.ticks[3] == 1727740800 && t.ticks[4] == 1735689600,
           "quarter starts are 1 Jan, 1 Apr, 1 Jul, 1 Oct (UTC, leap year)");

    t = chart_time_ticks(946684800, 1893456000, 6); // 2000-01-01 .. 2030-01-01
    expect(t.step_months == 120 && t.ticks.size() == 4 && t.ticks[1] == 1262304000 &&
               t.ticks[2] == 1577836800,
           "thirty years -> decade starts");

    // Mid-month start: the first tick is the next aligned month start, never before from.
    t = chart_time_ticks(1705000000, 1735689600, 6);
    expect(!t.ticks.empty() && t.ticks.front() >= 1705000000, "no tick before from");
}

void time_ticks_bounded_and_sorted() {
    const std::int64_t froms[] = {-4000000000, -1, 0, 1700000000};
    const std::int64_t spans[] = {1, 59, 3600, 90000, 4000000, 300000000, 4000000000};
    for (const std::int64_t from : froms) {
        for (const std::int64_t span : spans) {
            const ChartTimeTicks t = chart_time_ticks(from, from + span, 6);
            bool ok = t.ticks.size() <= 12;
            for (std::size_t i = 0; i < t.ticks.size(); ++i) {
                ok = ok && t.ticks[i] >= from && t.ticks[i] <= from + span &&
                     (i == 0 || t.ticks[i] > t.ticks[i - 1]);
            }
            expect(ok, "ticks lie inside the range, ascend and stay few");
        }
    }
}

} // namespace

int main() {
    linear_cases();
    linear_sweep_covers_data();
    time_fixed_steps();
    time_calendar_steps();
    time_ticks_bounded_and_sorted();
    if (g_failures == 0) {
        std::puts("chart_scale_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}
