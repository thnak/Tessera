// SPDX-License-Identifier: MIT
//
// Calendar arithmetic and the Instant, DateOnly, LocalDateTime and DateTimeOffset value types:
// round trips, leap years, range ends, ordering semantics.

#include "tessera/time/civil.hpp"
#include "tessera/time/date_only.hpp"
#include "tessera/time/date_time_offset.hpp"
#include "tessera/time/instant.hpp"
#include "tessera/time/local_date_time.hpp"
#include "time_test_support.hpp"

#include <cstdint>

namespace {

using namespace tessera::time;
using tessera::time_test::expect;

void known_day_counts() {
    expect(days_from_civil(1970, 1, 1) == 0, "epoch is day 0");
    expect(days_from_civil(1969, 12, 31) == -1, "the day before the epoch");
    expect(days_from_civil(2000, 1, 1) == 10957, "2000-01-01");
    expect(days_from_civil(2000, 3, 1) == 11017, "2000-03-01 (after the leap day)");
    expect(days_from_civil(2026, 12, 8) == 20795, "2026-12-08");
    expect(days_from_civil(1900, 1, 1) == -25567, "1900-01-01");
    expect(days_from_civil(2100, 3, 1) == 47541, "2100-03-01 (2100 is not a leap year)");
    expect(days_from_civil(0, 3, 1) == -719468, "0000-03-01 is the algorithm epoch");
}

void leap_years() {
    expect(!is_leap_year(1900) && is_leap_year(2000) && is_leap_year(2024) && !is_leap_year(2100),
           "century rules");
    expect(is_leap_year(0) && is_leap_year(-4) && !is_leap_year(-1) && is_leap_year(-400) &&
               !is_leap_year(-100),
           "proleptic years at and below zero");
    expect(days_in_month(2024, 2) == 29 && days_in_month(2023, 2) == 28 &&
               days_in_month(2026, 4) == 30 && days_in_month(2026, 12) == 31 &&
               days_in_month(2026, 0) == 0 && days_in_month(2026, 13) == 0,
           "days in month");
    expect(DateOnly::make(2024, 2, 29).has_value() && !DateOnly::make(2023, 2, 29).has_value() &&
               !DateOnly::make(2026, 4, 31).has_value() &&
               !DateOnly::make(2026, 0, 1).has_value() && !DateOnly::make(2026, 1, 0).has_value(),
           "DateOnly rejects days that do not exist");
}

// Every day of 2,400 years round trips and counts up by one.
void day_round_trip() {
    std::int64_t previous = days_from_civil(-400, 1, 1) - 1;
    bool dense_ok = true;
    for (std::int64_t y = -400; y < 2000; ++y) {
        for (int m = 1; m <= 12; ++m) {
            for (int d = 1; d <= days_in_month(y, m); ++d) {
                const std::int64_t days = days_from_civil(y, m, d);
                const auto ymd = civil_from_days(days);
                dense_ok = dense_ok && days == previous + 1 && ymd && ymd->year == y &&
                           ymd->month == m && ymd->day == d;
                previous = days;
            }
        }
    }
    expect(dense_ok, "every day from -400 to 1999 round trips and increases by one");

    // A sparse walk over the whole supported range.
    bool sparse_ok = true;
    const std::int64_t lo = days_from_civil(kMinYear, 1, 1);
    const std::int64_t hi = days_from_civil(kMaxYear, 12, 31);
    for (std::int64_t days = lo; days <= hi; days += 997) {
        const auto ymd = civil_from_days(days);
        sparse_ok = sparse_ok && ymd && is_valid_civil_date(ymd->year, ymd->month, ymd->day) &&
                    days_from_civil(ymd->year, ymd->month, ymd->day) == days;
    }
    expect(sparse_ok, "a sparse walk over the full range round trips");
}

void range_ends() {
    expect(DateOnly::make(kMinYear, 1, 1).has_value() &&
               DateOnly::make(kMaxYear, 12, 31).has_value(),
           "the first and last supported dates exist");
    expect(!DateOnly::make(kMinYear - 1, 12, 31).has_value() &&
               !DateOnly::make(kMaxYear + 1, 1, 1).has_value(),
           "one year beyond either end is rejected");
    const std::int64_t first = days_from_civil(kMinYear, 1, 1);
    const std::int64_t last = days_from_civil(kMaxYear, 12, 31);
    expect(DateOnly::from_days_since_epoch(first)->year() == kMinYear &&
               !DateOnly::from_days_since_epoch(first - 1) &&
               DateOnly::from_days_since_epoch(last)->day() == 31 &&
               !DateOnly::from_days_since_epoch(last + 1),
           "day counts are range checked");
    // The largest civil date still fits int64 microseconds, with a day of offset to spare.
    expect(last * kMicrosPerDay + 2 * kMicrosPerDay > 0, "the last supported day fits int64");
    const auto edge = LocalDateTime::make(kMaxYear, 12, 31, 23, 59, 59, 999'999);
    expect(edge && LocalDateTime::from_local_micros(edge->local_micros()) == edge,
           "the last supported wall clock round trips");
    expect(!LocalDateTime::from_local_micros(last * kMicrosPerDay + kMicrosPerDay), "beyond range");
    expect(Instant::calendar_min() < Instant::calendar_max() &&
               DateTimeOffset::from_utc(Instant::calendar_min()).local().has_value() &&
               DateTimeOffset::from_utc(Instant::calendar_max()).local().has_value() &&
               !DateTimeOffset::from_utc(Instant::max()).local().has_value() &&
               !DateTimeOffset::from_utc(Instant::min()).local().has_value(),
           "calendar_min/max have a calendar form, the int64 ends do not");
}

void local_date_time_fields() {
    const auto value = LocalDateTime::make(2026, 12, 8, 10, 5, 7, 123'456);
    expect(value && value->year() == 2026 && value->month() == 12 && value->day() == 8 &&
               value->hour() == 10 && value->minute() == 5 && value->second() == 7 &&
               value->microsecond() == 123'456,
           "fields");
    expect(value && LocalDateTime::from_local_micros(value->local_micros()) == value,
           "local_micros round trip");
    expect(!LocalDateTime::make(2026, 12, 8, 24) && !LocalDateTime::make(2026, 12, 8, 0, 60) &&
               !LocalDateTime::make(2026, 12, 8, 0, 0, 60) &&
               !LocalDateTime::make(2026, 12, 8, 0, 0, 0, 1'000'000) &&
               !LocalDateTime::make(2026, 12, 8, -1),
           "no hour 24, no leap second, no out-of-range field");
    const auto before_epoch = LocalDateTime::from_local_micros(-1);
    expect(before_epoch && before_epoch->year() == 1969 && before_epoch->month() == 12 &&
               before_epoch->day() == 31 && before_epoch->hour() == 23 &&
               before_epoch->minute() == 59 && before_epoch->second() == 59 &&
               before_epoch->microsecond() == 999'999 && before_epoch->local_micros() == -1,
           "one microsecond before the epoch");
    const auto a = LocalDateTime::make(2026, 12, 8, 10);
    const auto b = LocalDateTime::make(2026, 12, 8, 10, 0, 0, 1);
    const auto c = LocalDateTime::make(2027, 1, 1);
    expect(a && b && c && *a < *b && *b < *c && *a == *a && *c > *a, "wall-clock order");
}

void instants() {
    expect(Instant::from_epoch(5, EpochUnit::Seconds)->micros() == 5'000'000 &&
               Instant::from_epoch(5, EpochUnit::Milliseconds)->micros() == 5'000 &&
               Instant::from_epoch(5, EpochUnit::Microseconds)->micros() == 5 &&
               Instant::from_epoch(-1, EpochUnit::Seconds)->micros() == -1'000'000,
           "epoch units");
    expect(!Instant::from_epoch(INT64_MAX / 1000 + 1, EpochUnit::Milliseconds) &&
               !Instant::from_epoch(INT64_MIN / 1'000'000 - 1, EpochUnit::Seconds) &&
               Instant::from_epoch(INT64_MAX, EpochUnit::Microseconds),
           "epoch overflow is caught, microseconds cannot overflow");
    expect(!Instant::max().plus_micros(1) && !Instant::min().plus_micros(-1) &&
               Instant::max().plus_micros(-1)->micros() == INT64_MAX - 1,
           "checked addition");
    expect(!Instant::min().micros_until(Instant::max()) &&
               Instant::from_micros(3).micros_until(Instant::from_micros(10)) == 7,
           "checked difference");
    expect(Instant::from_micros(1) < Instant::from_micros(2) &&
               Instant::from_micros(2) == Instant::from_micros(2),
           "integer order");
}

void offsets_compare_by_instant() {
    const auto local_plus7 = LocalDateTime::make(2026, 12, 8, 10);
    const auto local_utc = LocalDateTime::make(2026, 12, 8, 3);
    const auto a = DateTimeOffset::from_local(*local_plus7, 420);
    const auto b = DateTimeOffset::from_local(*local_utc, 0);
    expect(a && b && *a == *b && !(*a < *b) && !(*a > *b), "10:00+07:00 equals 03:00Z");
    expect(a && a->offset_minutes() == 420 && a->local() == local_plus7,
           "the written offset and wall clock survive");
    expect(b && b->local() == local_utc && b->instant().micros() == 1796698800000000,
           "2026-12-08T03:00Z in microseconds");
    expect(!DateTimeOffset::make(Instant{}, 1440) && !DateTimeOffset::make(Instant{}, -1440) &&
               DateTimeOffset::make(Instant{}, 1439) && DateTimeOffset::make(Instant{}, -1439),
           "offset limits are plus or minus 23:59");
    const auto later = DateTimeOffset::make(Instant::from_micros(1), -600);
    expect(later && b && *later < *b, "order uses the instant, not the written offset");
}

} // namespace

int main() {
    known_day_counts();
    leap_years();
    day_round_trip();
    range_ends();
    local_date_time_fields();
    instants();
    offsets_compare_by_instant();
    return tessera::time_test::finish("time_calendar");
}
