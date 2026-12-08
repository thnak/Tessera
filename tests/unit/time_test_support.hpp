// SPDX-License-Identifier: MIT
//
// Shared helpers of the time-model tests: an expect counter, civil-to-Instant shorthand, and two
// fake zone providers with known transitions (no clock, no system zone database).

#pragma once

#include "tessera/time/civil.hpp"
#include "tessera/time/instant.hpp"
#include "tessera/time/zone_provider.hpp"

#include <cstdint>
#include <cstdio>

namespace tessera::time_test {

#ifdef __SIZEOF_INT128__
// A 128-bit reference for exact integer checks; __extension__ keeps -Wpedantic quiet.
__extension__ typedef unsigned __int128 U128;
#endif

inline int g_failures = 0;

inline void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

[[nodiscard]] inline int finish(const char* name) {
    std::fprintf(stderr, "%s: %s\n", name, g_failures == 0 ? "ok" : "FAILED");
    return g_failures == 0 ? 0 : 1;
}

// The UTC instant of a civil date and time.
[[nodiscard]] inline tessera::time::Instant utc(std::int64_t year, int month, int day, int hour = 0,
                                                int minute = 0, int second = 0,
                                                std::int64_t micro = 0) {
    using namespace tessera::time;
    return Instant::from_micros(days_from_civil(year, month, day) * kMicrosPerDay +
                                hour * kMicrosPerHour + minute * kMicrosPerMinute +
                                second * kMicrosPerSecond + micro);
}

// A US-style rule: standard -05:00, DST -04:00 from the second Sunday of March 02:00 standard
// (07:00Z) to the first Sunday of November 02:00 DST (06:00Z). In 2026: 2026-03-08 and 2026-11-01.
class FakeDstProvider final : public tessera::time::ZoneProvider {
public:
    static constexpr std::int32_t kStandard = -18000;
    static constexpr std::int32_t kDaylight = -14400;

    [[nodiscard]] std::expected<std::int32_t, tessera::time::TimeError>
    utc_offset_seconds(tessera::time::Instant at) const noexcept override {
        using namespace tessera::time;
        const auto ymd = civil_from_days(floor_div(at.micros(), kMicrosPerDay));
        if (!ymd) {
            return kStandard;
        }
        const std::int64_t year = ymd->year;
        const std::int64_t start = sunday(year, 3, 2) * kMicrosPerDay + 7 * kMicrosPerHour;
        const std::int64_t end = sunday(year, 11, 1) * kMicrosPerDay + 6 * kMicrosPerHour;
        return at.micros() >= start && at.micros() < end ? kDaylight : kStandard;
    }

private:
    // Days since the epoch of the nth Sunday (1-based) of a month.
    static std::int64_t sunday(std::int64_t year, int month, int nth) {
        using namespace tessera::time;
        const std::int64_t first = days_from_civil(year, month, 1);
        const std::int64_t weekday = floor_mod(first + 4, 7); // 0 = Sunday
        return first + floor_mod(7 - weekday, 7) + 7 * (nth - 1);
    }
};

// One transition: `before` seconds until `at`, `after` from `at` on.
class FakeStepProvider final : public tessera::time::ZoneProvider {
public:
    FakeStepProvider(tessera::time::Instant at, std::int32_t before, std::int32_t after)
        : at_(at),
          before_(before),
          after_(after) {}

    [[nodiscard]] std::expected<std::int32_t, tessera::time::TimeError>
    utc_offset_seconds(tessera::time::Instant at) const noexcept override {
        return at < at_ ? before_ : after_;
    }

private:
    tessera::time::Instant at_;
    std::int32_t before_;
    std::int32_t after_;
};

} // namespace tessera::time_test
