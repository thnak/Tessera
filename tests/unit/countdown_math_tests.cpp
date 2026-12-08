// SPDX-License-Identifier: MIT
//
// The integer arithmetic written into packages/tessera-ui/Countdown.tsx (a days-from-civil count
// with floor and multiply only, then the split of the remaining whole seconds into days, hours,
// minutes and seconds) is a pure-expression copy that cannot call C++. This test repeats those
// expressions with the same integer and floor operations and proves them against
// tessera::time::DateOnly: the day difference of two yyyymmdd keys over 1900-2200 (month ends, leap
// days, year ends) and the unit split.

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

// Countdown.tsx: tera, tyoe, tmp, tdoy, tdays (and the same for now)
int tsx_days(int key) {
    const int y = floor_div(key, 10000);
    const int m = floor_div(key - 10000 * y, 100);
    const int d = key - 10000 * y - 100 * m;
    const int ay = m <= 2 ? y - 1 : y;
    const int era = floor_div(ay, 400);
    const int yoe = ay - 400 * era;
    const int mp = m > 2 ? m - 3 : m + 9;
    const int doy = floor_div(153 * mp + 2, 5) + d - 1;
    return era * 146097 + yoe * 365 + floor_div(yoe, 4) - floor_div(yoe, 100) + doy;
}

// Countdown.tsx: left
long tsx_left(int target, int target_time, int now, int now_time, int now_second) {
    const int th = floor_div(target_time, 100);
    const int tmin = target_time - 100 * th;
    const int nh = floor_div(now_time, 100);
    const int nmin = now_time - 100 * nh;
    return static_cast<long>(tsx_days(target) - tsx_days(now)) * 86400 + th * 3600 + tmin * 60 -
           (nh * 3600 + nmin * 60 + now_second);
}

int key_of(const DateOnly& date) {
    return date.year() * 10000 + date.month() * 100 + date.day();
}

void day_difference_matches_date_only() {
    // Every day of 1900-2200 against its successor and against a date 400 days later.
    const auto start = DateOnly::make(1900, 1, 1);
    const auto end = DateOnly::make(2200, 12, 31);
    expect(start.has_value() && end.has_value(), "the range is valid");
    if (!start || !end) {
        return;
    }
    for (std::int64_t n = start->days_since_epoch(); n <= end->days_since_epoch(); ++n) {
        const auto a = DateOnly::from_days_since_epoch(n);
        const auto b = DateOnly::from_days_since_epoch(n + 400);
        expect(a.has_value() && b.has_value(), "dates in range");
        if (!a || !b) {
            return;
        }
        expect(tsx_days(key_of(*b)) - tsx_days(key_of(*a)) == 400, "400 days apart");
        // The TSX count omits the constant 719468 (it cancels in a difference), so anchor it at the
        // epoch.
        expect(tsx_days(key_of(*a)) - tsx_days(19700101) == n,
               "the count is the days since the epoch");
    }
}

void unit_split() {
    // 2026-12-08 22:30:15 to 2027-01-01 00:00 is 23 days 1 hour 29 minutes 45 seconds.
    const long left = tsx_left(20270101, 0, 20261208, 2230, 15);
    expect(left == 23L * 86400 + 3600 + 29 * 60 + 45, "seconds to the target");
    const int days = floor_div(static_cast<int>(left), 86400);
    const int hours = floor_div(static_cast<int>(left) - days * 86400, 3600);
    const int mins = floor_div(static_cast<int>(left) - days * 86400 - hours * 3600, 60);
    const int secs = static_cast<int>(left) - days * 86400 - hours * 3600 - mins * 60;
    expect(days == 23 && hours == 1 && mins == 29 && secs == 45, "the split is 23d 01h 29m 45s");
    expect(tsx_left(20261208, 900, 20261208, 900, 0) == 0, "at the target is zero");
    expect(tsx_left(20261208, 900, 20261208, 900, 1) == -1, "past the target is negative");
    expect(tsx_left(20240301, 0, 20240228, 0, 0) == 2L * 86400,
           "28 Feb to 1 Mar 2024 crosses 29 Feb");
    expect(tsx_left(21000301, 0, 21000228, 0, 0) == 86400, "28 Feb to 1 Mar 2100 has no 29 Feb");
}

} // namespace

int main() {
    day_difference_matches_date_only();
    unit_split();
    return tessera::time_test::g_failures == 0 ? 0 : 1;
}
