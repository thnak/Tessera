// SPDX-License-Identifier: MIT
//
// Instant: an absolute point on the UTC timeline, int64 microseconds since 1970-01-01T00:00:00Z
// (about plus or minus 292,000 years). No zone, no calendar; ordering is the integer ordering.

#pragma once

#include "tessera/time/civil.hpp"

#include <compare>
#include <cstdint>
#include <limits>
#include <optional>

namespace tessera::time {

enum class EpochUnit : std::uint8_t { Seconds, Milliseconds, Microseconds };

class Instant {
public:
    constexpr Instant() noexcept = default;

    [[nodiscard]] static constexpr Instant from_micros(std::int64_t micros) noexcept {
        Instant out;
        out.micros_ = micros;
        return out;
    }

    [[nodiscard]] static constexpr Instant min() noexcept {
        return from_micros(std::numeric_limits<std::int64_t>::min());
    }
    [[nodiscard]] static constexpr Instant max() noexcept {
        return from_micros(std::numeric_limits<std::int64_t>::max());
    }

    // The instants that have a calendar form with room for any zone offset: the start of year
    // -279999 and of year 279999 (UTC). Chart views live inside this range.
    [[nodiscard]] static constexpr Instant calendar_min() noexcept {
        return from_micros(days_from_civil(-(kMaxYear - 1), 1, 1) * kMicrosPerDay);
    }
    [[nodiscard]] static constexpr Instant calendar_max() noexcept {
        return from_micros(days_from_civil(kMaxYear - 1, 1, 1) * kMicrosPerDay);
    }

    // A number of seconds, milliseconds or microseconds since the epoch; nullopt on overflow.
    [[nodiscard]] static constexpr std::optional<Instant> from_epoch(std::int64_t value,
                                                                     EpochUnit unit) noexcept {
        switch (unit) {
        case EpochUnit::Seconds: {
            const auto scaled = checked_mul_positive(value, kMicrosPerSecond);
            return scaled ? std::optional<Instant>(from_micros(*scaled)) : std::nullopt;
        }
        case EpochUnit::Milliseconds: {
            const auto scaled = checked_mul_positive(value, 1000);
            return scaled ? std::optional<Instant>(from_micros(*scaled)) : std::nullopt;
        }
        case EpochUnit::Microseconds:
            return from_micros(value);
        }
        return std::nullopt;
    }

    [[nodiscard]] constexpr std::int64_t micros() const noexcept {
        return micros_;
    }

    [[nodiscard]] constexpr std::optional<Instant> plus_micros(std::int64_t delta) const noexcept {
        const auto sum = checked_add(micros_, delta);
        return sum ? std::optional<Instant>(from_micros(*sum)) : std::nullopt;
    }

    // later - *this; nullopt on overflow.
    [[nodiscard]] constexpr std::optional<std::int64_t> micros_until(Instant later) const noexcept {
        return checked_sub(later.micros_, micros_);
    }

    friend constexpr bool operator==(const Instant&, const Instant&) noexcept = default;
    friend constexpr std::strong_ordering operator<=>(const Instant&,
                                                      const Instant&) noexcept = default;

private:
    std::int64_t micros_ = 0;
};

} // namespace tessera::time
