// SPDX-License-Identifier: MIT
//
// The integer date arithmetic written into
// packages/tessera-ui/{WeekStrip,WeekStripDay,HeatmapCalendar,
// HeatmapColumn,HeatmapCell,MonthPicker,YearPicker}*.tsx (the days-from-civil encode, the
// civil-from-days decode, the weekday as (day + 4) mod 7, the lead blanks of a first weekday, the
// heatmap slot layout and month-label rule, the month and year grid keys) is a pure-expression copy
// that cannot call C++. This test repeats those expressions with the same integer and floor
// operations and proves them against tessera::time::DateOnly and civil.hpp.

#include "tessera/time/civil.hpp"
#include "tessera/time/date_only.hpp"
#include "time_test_support.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

using tessera::time::DateOnly;
using tessera::time_test::expect;

int fl(int a, int b) {
    return static_cast<int>(std::floor(static_cast<double>(a) / static_cast<double>(b)));
}

int tsx_mod(int x, int n) {
    return x - n * fl(x, n);
}

// WeekStrip.tsx / HeatmapCalendar.tsx: the q* block, a yyyymmdd key to a day number.
int tsx_encode(int key) {
    const int y0 = fl(key, 10000);
    const int m0 = fl(key - y0 * 10000, 100);
    const int d0 = key - y0 * 10000 - m0 * 100;
    const int cy = m0 < 3 ? y0 - 1 : y0;
    const int era = fl(cy, 400);
    const int yoe = cy - era * 400;
    const int doy = fl(153 * (m0 > 2 ? m0 - 3 : m0 + 9) + 2, 5) + d0 - 1;
    return era * 146097 + yoe * 365 + fl(yoe, 4) - fl(yoe, 100) + doy - 719468;
}

struct Ymd {
    int y;
    int m;
    int d;
};

// WeekStripDay.tsx / HeatmapCell.tsx / HeatmapColumn.tsx: the c*/l*/s*/e* blocks, a day number to a
// date.
Ymd tsx_decode(int day) {
    const int z = day + 719468;
    const int era = fl(z, 146097);
    const int doe = z - era * 146097;
    const int yoe = fl(doe - fl(doe, 1460) + fl(doe, 36524) - fl(doe, 146096), 365);
    const int doy = doe - (365 * yoe + fl(yoe, 4) - fl(yoe, 100));
    const int mp = fl(5 * doy + 2, 153);
    const int d = doy - fl(153 * mp + 2, 5) + 1;
    const int m = mp < 10 ? mp + 3 : mp - 9;
    return {yoe + era * 400 + (m < 3 ? 1 : 0), m, d};
}

int key_of(const Ymd& v) {
    return v.y * 10000 + v.m * 100 + v.d;
}

int tsx_weekday(int day) {
    return (day + 4) - 7 * fl(day + 4, 7);
}

int tsx_lead(int day, int first_day) {
    const int dow = tsx_weekday(day);
    return dow - first_day + 7 - 7 * fl(dow - first_day + 7, 7);
}

void encode_decode_match_date_only() {
    for (int y = 1900; y <= 2200; ++y) {
        for (int m = 1; m <= 12; ++m) {
            for (int d = 1; d <= tessera::time::days_in_month(y, m); ++d) {
                const auto date = DateOnly::make(y, m, d);
                expect(date.has_value(), "a calendar day is valid");
                if (!date) {
                    return;
                }
                const int key = y * 10000 + m * 100 + d;
                const int day = tsx_encode(key);
                expect(day == date->days_since_epoch(), "encode is the DateOnly day count");
                const Ymd back = tsx_decode(day);
                expect(key_of(back) == key, "decode inverts encode");
                const int ref = static_cast<int>(((date->days_since_epoch() % 7) + 7 + 4) % 7);
                expect(tsx_weekday(day) == ref, "weekday is (day + 4) mod 7, Sunday = 0");
            }
        }
    }
    // Far outside the usual range and before the epoch.
    for (const int key : {10101, 16000101, 19000101, 19691231, 19700101, 22001231, 29991231}) {
        const Ymd v{key / 10000, key / 100 % 100, key % 100};
        const int day = tsx_encode(key);
        expect(DateOnly::make(v.y, v.m, v.d)->days_since_epoch() == day, "edge key encode");
        expect(key_of(tsx_decode(day)) == key, "edge key decode");
    }
}

// WeekStrip.tsx: start = seed day - lead; every start is the first weekday, and stepping a week at
// a time crosses month and year borders without a special case.
void week_strip_start_and_steps() {
    for (int first_day = 0; first_day <= 6; ++first_day) {
        for (int key = 20241220; key <= 20250115; ++key) {
            const Ymd v{key / 10000, key / 100 % 100, key % 100};
            if (!DateOnly::make(v.y, v.m, v.d)) {
                continue;
            }
            const int num = tsx_encode(key);
            const int lead = tsx_lead(num, first_day);
            expect(lead >= 0 && lead <= 6, "the strip start is at most six days back");
            const int start = num - lead;
            expect(tsx_weekday(start) == first_day, "the strip starts on the first weekday");
            expect(start <= num && num < start + 7, "the seed day is in the first week");
            for (int step = 0; step < 3; ++step) {
                const int next = start + 7 * step;
                const auto civil = tessera::time::civil_from_days(next);
                const Ymd got = tsx_decode(next);
                expect(civil && civil->year == got.y && civil->month == got.m &&
                           civil->day == got.d,
                       "a week step decodes to the civil date");
                expect(tsx_weekday(next) == first_day, "a week step keeps the weekday");
            }
        }
    }
    // nextOff / prevOff read the keys of start and start + n - 1; keys order like dates.
    const int a = key_of(tsx_decode(tsx_encode(20261231)));
    const int b = key_of(tsx_decode(tsx_encode(20261231) + 1));
    expect(a == 20261231 && b == 20270101 && a < b, "a year border keeps key order");
}

// HeatmapCalendar.tsx and HeatmapColumn.tsx: slot s = lead + i is column s / 7, row s % 7; the
// slice of column c is [max(c * 7 - lead, 0), c * 7 - lead + 7); the month label shows when the
// column holds the 1st, that is when the day of month of its seventh slot is 1 to 7.
void heatmap_layout() {
    const int starts[] = {20260101, 20260106, 20251228, 20240229, 20261231, 20270101, 20260301};
    for (const int start_key : starts) {
        const int start = tsx_encode(start_key);
        for (int first_day = 0; first_day <= 6; ++first_day) {
            const int lead = tsx_lead(start, first_day);
            const int weeks = 53;
            const int capacity = weeks * 7 - lead;
            expect(capacity >= 53 * 7 - 6 && capacity <= 53 * 7, "capacity of 53 weeks");
            const int values = std::min(capacity, 371);
            std::vector<int> seen(static_cast<std::size_t>(values), 0);
            for (int col = 0; col < weeks; ++col) {
                const int lo = std::clamp(col * 7 - lead, 0, 371);
                const int hi = std::min(col * 7 - lead + 7, values);
                for (int i = lo; i < hi; ++i) {
                    const int slot = lead + i;
                    expect(slot / 7 == col, "the value sits in its week column");
                    // The row of the cell is its weekday in the first weekday's order.
                    expect(slot % 7 == tsx_mod(tsx_weekday(start + i) - first_day + 7, 7),
                           "the value sits in the row of its weekday");
                    // HeatmapColumn: day = base + (col == 0 ? lead : 0) + local index.
                    const int base = start + col * 7 - lead;
                    const int day = base + (col == 0 ? lead : 0) + (i - lo);
                    expect(day == start + i, "the cell day number is start + index");
                    ++seen[static_cast<std::size_t>(i)];
                }
                const int base = start + col * 7 - lead;
                bool holds_first = false;
                for (int s = 0; s < 7; ++s) {
                    holds_first = holds_first || tsx_decode(base + s).d == 1;
                }
                expect(
                    (tsx_decode(base + 6).d <= 7) == holds_first,
                    "month label rule: the seventh slot's day <= 7 iff the column holds the 1st");
            }
            for (const int count : seen) {
                expect(count == 1, "every value is in exactly one column");
            }
        }
    }
}

// MonthPickerRow.tsx: month = row * 3 + i + 1, key = year * 100 + month. YearPicker.tsx: dec is the
// decade start, rows show dec - 1 to dec + 10, prev/next step a decade.
void month_and_year_grids() {
    int seen[12] = {};
    for (int row = 0; row < 4; ++row) {
        for (int i = 0; i < 3; ++i) {
            const int month = row * 3 + i + 1;
            ++seen[month - 1];
            const int key = 2026 * 100 + month;
            const auto date = DateOnly::make(key / 100, key % 100, 1);
            expect(date.has_value() && date->year() == 2026 && date->month() == month,
                   "a month key converts with DateOnly::make");
        }
    }
    for (const int count : seen) {
        expect(count == 1, "the month grid lists each month once");
    }
    expect(2026 * 100 + 12 < 2027 * 100 + 1, "month key order is date order");

    for (int seed = 1900; seed <= 2100; ++seed) {
        const int dec = 10 * fl(seed, 10);
        expect(dec <= seed && seed < dec + 10 && dec % 10 == 0, "the decade contains the seed");
        int years[12] = {};
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 3; ++col) {
                const int year = dec - 1 + row * 3 + col;
                expect(year >= dec - 1 && year <= dec + 10, "the grid spans dec - 1 to dec + 10");
                ++years[year - (dec - 1)];
            }
        }
        for (const int count : years) {
            expect(count == 1, "the year grid lists each year once");
        }
    }
    // prevOff / nextOff: with min 2015 and max 2034 the decade 2010 can still go next, not
    // previous (2010 <= min), and 2030 can go previous but not next (2040 > max).
    const int min = 2015;
    const int max = 2034;
    expect(2010 <= min && !(2020 <= min), "prev is off at the decade holding min only");
    expect(2030 + 10 > max && !(2020 + 10 > max), "next is off at the decade holding max only");
}

} // namespace

int main() {
    encode_decode_match_date_only();
    week_strip_start_and_steps();
    heatmap_layout();
    month_and_year_grids();
    return tessera::time_test::finish("date_views_math");
}
