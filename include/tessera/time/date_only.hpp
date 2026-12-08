// SPDX-License-Identifier: MIT
//
// DateOnly: a civil date (proleptic Gregorian) with no time and no zone. Always valid: the only way
// to build one is make() or from_days_since_epoch(), both range-checked.

#pragma once

#include "tessera/time/civil.hpp"

#include <compare>
#include <cstdint>
#include <optional>

namespace tessera::time {

class DateOnly {
public:
    constexpr DateOnly() noexcept = default; // 1970-01-01

    [[nodiscard]] static constexpr std::optional<DateOnly> make(std::int64_t year, int month,
                                                                int day) noexcept {
        if (!is_valid_civil_date(year, month, day)) {
            return std::nullopt;
        }
        DateOnly out;
        out.year_ = static_cast<std::int32_t>(year);
        out.month_ = static_cast<std::uint8_t>(month);
        out.day_ = static_cast<std::uint8_t>(day);
        return out;
    }

    [[nodiscard]] static constexpr std::optional<DateOnly>
    from_days_since_epoch(std::int64_t days) noexcept {
        const auto ymd = civil_from_days(days);
        if (!ymd) {
            return std::nullopt;
        }
        DateOnly out;
        out.year_ = ymd->year;
        out.month_ = ymd->month;
        out.day_ = ymd->day;
        return out;
    }

    [[nodiscard]] constexpr std::int32_t year() const noexcept {
        return year_;
    }
    [[nodiscard]] constexpr int month() const noexcept {
        return month_;
    }
    [[nodiscard]] constexpr int day() const noexcept {
        return day_;
    }

    [[nodiscard]] constexpr std::int64_t days_since_epoch() const noexcept {
        return days_from_civil(year_, month_, day_);
    }

    friend constexpr bool operator==(const DateOnly&, const DateOnly&) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(const DateOnly&,
                                                      const DateOnly&) noexcept = default;

private:
    std::int32_t year_ = 1970;
    std::uint8_t month_ = 1;
    std::uint8_t day_ = 1;
};

} // namespace tessera::time
