// SPDX-License-Identifier: MIT
//
// The integer date arithmetic written into packages/tessera-ui/Calendar.tsx (days in a month, the
// weekday of the 1st by Zeller's congruence, the leading blanks for a first weekday) is a
// pure-expression copy that cannot call C++. This test repeats those expressions with the same
// integer and floor operations and proves them against tessera::time::DateOnly and civil.hpp over
// 1900-2200, for all seven first weekdays, plus the yyyymmdd key round trip the components use.

#include "tessera/time/civil.hpp"
#include "tessera/time/date_only.hpp"
#include "time_test_support.hpp"

#include <cmath>
#include <cstdint>

namespace {

using tessera::time::DateOnly;
using tessera::time_test::expect;

int floor_div(int a, int b) {
    return static_cast<int>(std::floor(static_cast<double>(a) / static_cast<double>(b)));
}

// Calendar.tsx writes every remainder as x - n * floor(x / n) (the code generator has no `%` yet).
int tsx_mod(int x, int n) {
    return x - n * floor_div(x, n);
}

// Calendar.tsx: dim
int tsx_days_in_month(int y, int m) {
    const bool leap = (tsx_mod(y, 4) == 0 && tsx_mod(y, 100) != 0) || tsx_mod(y, 400) == 0;
    return m == 2 ? (leap ? 29 : 28) : (m == 4 || m == 6 || m == 9 || m == 11) ? 30 : 31;
}

// Calendar.tsx: zm, zy, zk, zj, zh, then (zh + 6) % 7 with Sunday = 0
int tsx_weekday_of_first(int y, int m) {
    const int zm = m < 3 ? m + 12 : m;
    const int zy = m < 3 ? y - 1 : y;
    const int zj = floor_div(zy, 100);
    const int zk = zy - 100 * zj;
    const int zs =
        1 + floor_div(13 * (zm + 1), 5) + zk + floor_div(zk, 4) + floor_div(zj, 4) + 5 * zj;
    return tsx_mod(tsx_mod(zs, 7) + 6, 7);
}

// The reference: 1970-01-01 was a Thursday (4 with Sunday = 0).
int reference_weekday(const DateOnly& date) {
    const std::int64_t days = date.days_since_epoch();
    return static_cast<int>(((days % 7) + 7 + 4) % 7);
}

void month_grid_matches_date_only() {
    for (int y = 1900; y <= 2200; ++y) {
        for (int m = 1; m <= 12; ++m) {
            const auto first = DateOnly::make(y, m, 1);
            expect(first.has_value(), "the 1st is a valid date");
            if (!first) {
                return;
            }
            expect(tsx_days_in_month(y, m) == tessera::time::days_in_month(y, m), "days in month");
            const int dow = tsx_weekday_of_first(y, m);
            expect(dow == reference_weekday(*first), "weekday of the 1st");
            for (int first_day = 0; first_day <= 6; ++first_day) {
                const int lead = tsx_mod(dow - first_day + 7, 7);
                expect(lead >= 0 && lead <= 6, "lead blanks are 0 to 6");
                // The cell at index `lead` is the 1st; it must fall in the column of its weekday.
                expect((lead + first_day) % 7 == dow, "the 1st sits in its weekday column");
                const int rows = (lead + tsx_days_in_month(y, m) + 6) / 7;
                expect(rows >= 4 && rows <= 6, "a month needs four to six rows");
            }
        }
    }
}

void key_round_trip() {
    const auto date = DateOnly::make(2026, 12, 8);
    expect(date.has_value(), "2026-12-08 is valid");
    const int key = date->year() * 10000 + date->month() * 100 + date->day();
    expect(key == 20261208, "the key is yyyymmdd");
    const auto back = DateOnly::make(key / 10000, key / 100 % 100, key % 100);
    expect(back.has_value() && *back == *date, "the key converts back with DateOnly::make");
    expect(DateOnly::make(2026, 12, 8) < DateOnly::make(2027, 1, 1) && 20261208 < 20270101,
           "key order is date order");
}

} // namespace

int main() {
    month_grid_matches_date_only();
    key_round_trip();
    return tessera::time_test::g_failures == 0 ? 0 : 1;
}
