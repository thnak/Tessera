// SPDX-License-Identifier: MIT
//
// Proleptic Gregorian calendar arithmetic over integers: civil date <-> days since 1970-01-01,
// using the published days-from-civil / civil-from-days method. Pure, constexpr, deterministic: no
// clock, no locale, no floating point. Calendar values are range-checked to kMinYear..kMaxYear so
// every civil time inside the range still fits an int64 microsecond count with room for a one-day
// offset.

#pragma once

#include <cstdint>
#include <limits>
#include <optional>

namespace tessera::time {

inline constexpr std::int32_t kMinYear = -280000;
inline constexpr std::int32_t kMaxYear = 280000;

inline constexpr std::int64_t kMicrosPerSecond = 1'000'000;
inline constexpr std::int64_t kMicrosPerMinute = 60 * kMicrosPerSecond;
inline constexpr std::int64_t kMicrosPerHour = 60 * kMicrosPerMinute;
inline constexpr std::int64_t kMicrosPerDay = 24 * kMicrosPerHour;

// Floor division and modulo: the remainder takes the sign of the divisor, so negative values
// (before 1970) bucket the same way as positive ones.
[[nodiscard]] constexpr std::int64_t floor_div(std::int64_t a, std::int64_t b) noexcept {
    const std::int64_t q = a / b;
    const std::int64_t r = a % b;
    return (r != 0 && ((r < 0) != (b < 0))) ? q - 1 : q;
}

[[nodiscard]] constexpr std::int64_t floor_mod(std::int64_t a, std::int64_t b) noexcept {
    return a - floor_div(a, b) * b;
}

[[nodiscard]] constexpr std::optional<std::int64_t> checked_add(std::int64_t a,
                                                                std::int64_t b) noexcept {
    constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
    if ((b > 0 && a > kMax - b) || (b < 0 && a < kMin - b)) {
        return std::nullopt;
    }
    return a + b;
}

[[nodiscard]] constexpr std::optional<std::int64_t> checked_sub(std::int64_t a,
                                                                std::int64_t b) noexcept {
    constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
    if ((b < 0 && a > kMax + b) || (b > 0 && a < kMin + b)) {
        return std::nullopt;
    }
    return a - b;
}

// a * m for a positive multiplier m.
[[nodiscard]] constexpr std::optional<std::int64_t> checked_mul_positive(std::int64_t a,
                                                                         std::int64_t m) noexcept {
    if (m <= 0 || a > std::numeric_limits<std::int64_t>::max() / m ||
        a < std::numeric_limits<std::int64_t>::min() / m) {
        return std::nullopt;
    }
    return a * m;
}

[[nodiscard]] constexpr bool is_leap_year(std::int64_t year) noexcept {
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

// Days in month 1..12 (0 for an invalid month).
[[nodiscard]] constexpr int days_in_month(std::int64_t year, int month) noexcept {
    constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 0;
    }
    return month == 2 && is_leap_year(year) ? 29 : kDays[month - 1];
}

[[nodiscard]] constexpr bool is_valid_civil_date(std::int64_t year, int month, int day) noexcept {
    return year >= kMinYear && year <= kMaxYear && day >= 1 && day <= days_in_month(year, month);
}

// Days since 1970-01-01 of a date the caller has already validated.
[[nodiscard]] constexpr std::int64_t days_from_civil(std::int64_t year, int month,
                                                     int day) noexcept {
    const std::int64_t y = month <= 2 ? year - 1 : year;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const std::int64_t yoe = y - era * 400;
    const std::int64_t mp = month > 2 ? month - 3 : month + 9;
    const std::int64_t doy = (153 * mp + 2) / 5 + day - 1;
    const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

struct CivilYmd {
    std::int32_t year = 1970;
    std::uint8_t month = 1;
    std::uint8_t day = 1;
};

// The date of a day count; nullopt outside kMinYear..kMaxYear.
[[nodiscard]] constexpr std::optional<CivilYmd> civil_from_days(std::int64_t days) noexcept {
    if (days < days_from_civil(kMinYear, 1, 1) || days > days_from_civil(kMaxYear, 12, 31)) {
        return std::nullopt;
    }
    const std::int64_t z = days + 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const std::int64_t doe = z - era * 146097;
    const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const std::int64_t mp = (5 * doy + 2) / 153;
    const std::int64_t day = doy - (153 * mp + 2) / 5 + 1;
    const std::int64_t month = mp < 10 ? mp + 3 : mp - 9;
    const std::int64_t year = yoe + era * 400 + (month <= 2 ? 1 : 0);
    return CivilYmd{static_cast<std::int32_t>(year), static_cast<std::uint8_t>(month),
                    static_cast<std::uint8_t>(day)};
}

} // namespace tessera::time
