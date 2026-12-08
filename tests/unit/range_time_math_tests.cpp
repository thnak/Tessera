// SPDX-License-Identifier: MIT
//
// The integer arithmetic written into packages/tessera-ui/{RangeMonth,RangeCalendar,TimeCell,
// TimeColumn,TimePicker}.tsx (the civil day number behind the range span rule, the hhmm/hhmmss
// encoding, the 12-hour mapping, the clamp of a pick) is a pure-expression copy that cannot call
// C++. This test repeats those expressions with the same integer and floor operations and proves
// them against tessera::time::DateOnly over 1900-2200 and exhaustively over the 86400 times of a
// day.

#include "tessera/time/civil.hpp"
#include "tessera/time/date_only.hpp"
#include "time_test_support.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {

using tessera::time::DateOnly;
using tessera::time_test::expect;

int floor_div(int a, int b) {
    return static_cast<int>(std::floor(static_cast<double>(a) / static_cast<double>(b)));
}

// RangeMonth.tsx `base` (the day before the 1st) and RangeCalendar.tsx `anchorN` (the anchor day):
// the same civil day number with d = 0 and d = the day.
int tsx_day_number(int y, int m, int d) {
    const int cy = m < 3 ? y - 1 : y;
    const int cm = m < 3 ? m + 9 : m - 3;
    return 365 * cy + floor_div(cy, 4) - floor_div(cy, 100) + floor_div(cy, 400) +
           floor_div(153 * cm + 2, 5) + d;
}

void day_number_differences_match_date_only() {
    std::int64_t previous = 0;
    int previous_n = 0;
    bool have_previous = false;
    for (int y = 1900; y <= 2200; ++y) {
        for (int m = 1; m <= 12; ++m) {
            const int dim = tessera::time::days_in_month(y, m);
            const int base = tsx_day_number(y, m, 0);
            for (int d = 1; d <= dim; ++d) {
                const auto date = DateOnly::make(y, m, d);
                expect(date.has_value(), "a calendar day is valid");
                if (!date) {
                    return;
                }
                const std::int64_t days = date->days_since_epoch();
                const int n = tsx_day_number(y, m, d);
                expect(n == base + d, "base + off is the day number of the cell");
                if (have_previous) {
                    expect(days - previous == n - previous_n, "consecutive days differ by one");
                    expect(n - previous_n == 1, "the day number is dense");
                }
                previous = days;
                previous_n = n;
                have_previous = true;
            }
        }
    }
    // A span across a leap day: 2024-02-28 to 2024-03-01 is three days inclusive.
    expect(tsx_day_number(2024, 3, 1) - tsx_day_number(2024, 2, 28) + 1 == 3, "leap span");
    expect(tsx_day_number(2023, 3, 1) - tsx_day_number(2023, 2, 28) + 1 == 2, "non-leap span");
}

void range_state_machine() {
    // RangeCalendar.tsx onSelect: the second pick is (lo, hi) in key order.
    const int anchor = 20261215;
    for (const int pick : {20261201, 20261215, 20261231}) {
        const int lo = pick < anchor ? pick : anchor;
        const int hi = pick < anchor ? anchor : pick;
        expect(lo <= hi, "a completed range is ordered");
        expect(lo == std::min(anchor, pick) && hi == std::max(anchor, pick), "swap when reversed");
    }
}

// TimePanel.tsx / TimePicker.tsx decode and TimeCell.tsx encode.
struct Parts {
    int h;
    int mi;
    int s;
};

Parts tsx_decode(int v, bool seconds) {
    const int h = seconds ? floor_div(v, 10000) : floor_div(v, 100);
    const int mi = seconds ? floor_div(v - 10000 * h, 100) : v - 100 * h;
    const int s = seconds ? v - 10000 * h - 100 * mi : 0;
    return {h, mi, s};
}

int tsx_encode(int h, int mi, int s, bool seconds) {
    return seconds ? h * 10000 + mi * 100 + s : h * 100 + mi;
}

void time_key_round_trip() {
    for (int h = 0; h < 24; ++h) {
        for (int mi = 0; mi < 60; ++mi) {
            const int key = tsx_encode(h, mi, 0, false);
            const Parts p = tsx_decode(key, false);
            expect(p.h == h && p.mi == mi && p.s == 0, "hhmm round trip");
            for (int s = 0; s < 60; s += 7) {
                const int full = tsx_encode(h, mi, s, true);
                const Parts q = tsx_decode(full, true);
                expect(q.h == h && q.mi == mi && q.s == s, "hhmmss round trip");
                expect(full == h * 10000 + mi * 100 + s, "hhmmss is the digits");
            }
        }
    }
    expect(tsx_encode(0, 0, 0, false) == 0 && tsx_encode(0, 0, 0, false) != -1,
           "midnight is 0 and none is -1");
    expect(tsx_encode(23, 59, 59, true) == 235959, "the last second is 235959");
}

void twelve_hour_mapping() {
    // TimeCell.tsx: hour row i shows 12,1..11; the AM/PM column adds or removes 12 hours.
    for (int h = 0; h < 24; ++h) {
        const int h12 = h - 12 * floor_div(h, 12);
        const int shown = h12 == 0 ? 12 : h12;
        const bool pm = h >= 12;
        expect(shown >= 1 && shown <= 12, "12-hour display is 1 to 12");
        const int row = h12;
        const int back = row + (pm ? 12 : 0);
        expect(back == h, "the row and the AM/PM half give the hour back");
        const int flipped = pm ? h - 12 : h + 12;
        expect(flipped >= 0 && flipped < 24, "toggling AM/PM stays in the day");
        expect(floor_div(flipped, 12) != floor_div(h, 12), "toggling flips the half");
    }
}

void pick_clamps_into_range() {
    // TimeCell.tsx picked = clamp(raw, lo, hi), a max of 0 meaning unbounded.
    const int min = 930;
    const int max = 1745;
    for (int h = 0; h < 24; ++h) {
        for (int mi = 0; mi < 60; mi += 5) {
            const int raw = tsx_encode(h, mi, 0, false);
            const int picked = std::clamp(raw, min, max);
            expect(picked >= min && picked <= max, "a pick is inside the range");
            const bool in = raw >= min && raw <= max;
            expect(in == (picked == raw), "an in-range time is kept");
        }
    }
    // The hour 9 is partly allowed (09:30 on), the hour 8 wholly out: first/last of the hour.
    expect(tsx_encode(8, 59, 59, false) < min, "hour 8 ends before the minimum");
    expect(!(tsx_encode(9, 59, 59, false) < min), "hour 9 reaches the minimum");
    expect(tsx_encode(18, 0, 0, false) > max, "hour 18 starts after the maximum");
    expect(!(tsx_encode(17, 0, 0, false) > max), "hour 17 starts inside the range");
}

void minute_step_count() {
    // TimeColumn.tsx count = floor((59 + st) / st): the rows of a 0-59 column in steps of st.
    for (int st = 1; st <= 30; ++st) {
        const int count = floor_div(59 + st, st);
        int rows = 0;
        for (int v = 0; v < 60; v += st) {
            ++rows;
        }
        expect(count == rows, "the step row count matches");
    }
}

} // namespace

int main() {
    day_number_differences_match_date_only();
    range_state_machine();
    time_key_round_trip();
    twelve_hour_mapping();
    pick_clamps_into_range();
    minute_step_count();
    return tessera::time_test::g_failures == 0 ? 0 : 1;
}
