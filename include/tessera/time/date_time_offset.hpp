// SPDX-License-Identifier: MIT
//
// DateTimeOffset: an Instant plus the UTC offset it was written with. Equality and order use the
// Instant only, so "10:00+07:00" equals "03:00Z"; offset_minutes() keeps what the writer said.

#pragma once

#include "tessera/time/civil.hpp"
#include "tessera/time/instant.hpp"
#include "tessera/time/local_date_time.hpp"

#include <compare>
#include <cstdint>
#include <optional>

namespace tessera::time {

inline constexpr int kMaxOffsetMinutes = 1439;

class DateTimeOffset {
public:
    constexpr DateTimeOffset() noexcept = default; // the epoch at offset 0

    [[nodiscard]] static constexpr std::optional<DateTimeOffset> make(Instant instant,
                                                                      int offset_minutes) noexcept {
        if (offset_minutes < -kMaxOffsetMinutes || offset_minutes > kMaxOffsetMinutes) {
            return std::nullopt;
        }
        DateTimeOffset out;
        out.instant_ = instant;
        out.offset_minutes_ = static_cast<std::int16_t>(offset_minutes);
        return out;
    }

    [[nodiscard]] static constexpr DateTimeOffset from_utc(Instant instant) noexcept {
        DateTimeOffset out;
        out.instant_ = instant;
        return out;
    }

    // The wall clock `local` written at `offset_minutes`; nullopt when the offset is out of range
    // or the instant does not fit.
    [[nodiscard]] static constexpr std::optional<DateTimeOffset>
    from_local(const LocalDateTime& local, int offset_minutes) noexcept {
        if (offset_minutes < -kMaxOffsetMinutes || offset_minutes > kMaxOffsetMinutes) {
            return std::nullopt;
        }
        const auto micros =
            checked_sub(local.local_micros(), std::int64_t{offset_minutes} * kMicrosPerMinute);
        if (!micros) {
            return std::nullopt;
        }
        return make(Instant::from_micros(*micros), offset_minutes);
    }

    [[nodiscard]] constexpr Instant instant() const noexcept {
        return instant_;
    }
    [[nodiscard]] constexpr int offset_minutes() const noexcept {
        return offset_minutes_;
    }

    // The wall clock at this value's own offset; nullopt when it is outside the calendar range.
    [[nodiscard]] constexpr std::optional<LocalDateTime> local() const noexcept {
        const auto micros =
            checked_add(instant_.micros(), std::int64_t{offset_minutes_} * kMicrosPerMinute);
        return micros ? LocalDateTime::from_local_micros(*micros) : std::nullopt;
    }

    friend constexpr bool operator==(const DateTimeOffset& a, const DateTimeOffset& b) noexcept {
        return a.instant_ == b.instant_;
    }
    friend constexpr std::strong_ordering operator<=>(const DateTimeOffset& a,
                                                      const DateTimeOffset& b) noexcept {
        return a.instant_ <=> b.instant_;
    }

private:
    Instant instant_;
    std::int16_t offset_minutes_ = 0;
};

} // namespace tessera::time
