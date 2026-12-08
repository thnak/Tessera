// SPDX-License-Identifier: MIT
//
// LocalDateTime: a civil date and time with no zone (year, month, day, hour, minute, second,
// microsecond). It has an order against other LocalDateTime values but no comparison with an
// Instant: that needs a zone (time_zone.hpp). Leap seconds (second 60) are not representable.

#pragma once

#include "tessera/time/civil.hpp"
#include "tessera/time/date_only.hpp"

#include <compare>
#include <cstdint>
#include <optional>

namespace tessera::time {

class LocalDateTime {
public:
    constexpr LocalDateTime() noexcept = default; // 1970-01-01T00:00:00

    [[nodiscard]] static constexpr std::optional<LocalDateTime> make(std::int64_t year, int month,
                                                                     int day, int hour = 0,
                                                                     int minute = 0, int second = 0,
                                                                     int microsecond = 0) noexcept {
        const auto date = DateOnly::make(year, month, day);
        if (!date || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 ||
            second > 59 || microsecond < 0 || microsecond > 999'999) {
            return std::nullopt;
        }
        LocalDateTime out;
        out.date_ = *date;
        out.micros_of_day_ = hour * kMicrosPerHour + minute * kMicrosPerMinute +
                             second * kMicrosPerSecond + microsecond;
        return out;
    }

    [[nodiscard]] static constexpr LocalDateTime from_date(DateOnly date) noexcept {
        LocalDateTime out;
        out.date_ = date;
        return out;
    }

    // Wall-clock microseconds since 1970-01-01T00:00 read as if the wall clock were UTC. The bridge
    // between a LocalDateTime and an Instant plus an offset.
    [[nodiscard]] static constexpr std::optional<LocalDateTime>
    from_local_micros(std::int64_t local_micros) noexcept {
        const auto date = DateOnly::from_days_since_epoch(floor_div(local_micros, kMicrosPerDay));
        if (!date) {
            return std::nullopt;
        }
        LocalDateTime out;
        out.date_ = *date;
        out.micros_of_day_ = floor_mod(local_micros, kMicrosPerDay);
        return out;
    }

    [[nodiscard]] constexpr std::int64_t local_micros() const noexcept {
        return date_.days_since_epoch() * kMicrosPerDay + micros_of_day_;
    }

    [[nodiscard]] constexpr DateOnly date() const noexcept {
        return date_;
    }
    [[nodiscard]] constexpr std::int32_t year() const noexcept {
        return date_.year();
    }
    [[nodiscard]] constexpr int month() const noexcept {
        return date_.month();
    }
    [[nodiscard]] constexpr int day() const noexcept {
        return date_.day();
    }
    [[nodiscard]] constexpr int hour() const noexcept {
        return static_cast<int>(micros_of_day_ / kMicrosPerHour);
    }
    [[nodiscard]] constexpr int minute() const noexcept {
        return static_cast<int>(micros_of_day_ / kMicrosPerMinute % 60);
    }
    [[nodiscard]] constexpr int second() const noexcept {
        return static_cast<int>(micros_of_day_ / kMicrosPerSecond % 60);
    }
    [[nodiscard]] constexpr int microsecond() const noexcept {
        return static_cast<int>(micros_of_day_ % kMicrosPerSecond);
    }
    [[nodiscard]] constexpr std::int64_t micros_of_day() const noexcept {
        return micros_of_day_;
    }

    friend constexpr bool operator==(const LocalDateTime&, const LocalDateTime&) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(const LocalDateTime&,
                                                      const LocalDateTime&) noexcept = default;

private:
    DateOnly date_;
    std::int64_t micros_of_day_ = 0;
};

} // namespace tessera::time
