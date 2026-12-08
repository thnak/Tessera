// SPDX-License-Identifier: MIT

#include "tessera/time/civil.hpp"
#include "tessera/time/time_zone.hpp"

#include <algorithm>

namespace tessera::time {
namespace {

constexpr std::int32_t kMaxOffsetSeconds = 86'399;

std::unexpected<TimeError> overflow() {
    return std::unexpected(TimeError{TimeErrorCode::Overflow, 0});
}

// local wall micros minus an offset in seconds.
std::optional<std::int64_t> instant_micros(std::int64_t local_micros, std::int32_t offset_s) {
    return checked_sub(local_micros, std::int64_t{offset_s} * kMicrosPerSecond);
}

Instant pick(Instant a, Instant b, CivilChoice choice) {
    return choice == CivilChoice::Earlier ? std::min(a, b) : std::max(a, b);
}

} // namespace

std::optional<TimeZone> TimeZone::fixed_offset(std::int32_t seconds) noexcept {
    if (seconds < -kMaxOffsetSeconds || seconds > kMaxOffsetSeconds) {
        return std::nullopt;
    }
    TimeZone zone;
    zone.kind_ = seconds == 0 ? Kind::Utc : Kind::FixedOffset;
    zone.offset_seconds_ = seconds;
    return zone;
}

TimeZone TimeZone::provided(const ZoneProvider& provider) noexcept {
    TimeZone zone;
    zone.kind_ = Kind::Provided;
    zone.provider_ = &provider;
    return zone;
}

std::expected<std::int32_t, TimeError> TimeZone::offset_seconds_at(Instant at) const noexcept {
    if (kind_ == Kind::Provided) {
        return provider_->utc_offset_seconds(at);
    }
    return offset_seconds_;
}

std::expected<LocalDateTime, TimeError> TimeZone::to_local(Instant at) const noexcept {
    const auto offset = offset_seconds_at(at);
    if (!offset) {
        return std::unexpected(offset.error());
    }
    const auto micros = checked_add(at.micros(), std::int64_t{*offset} * kMicrosPerSecond);
    if (!micros) {
        return overflow();
    }
    const auto local = LocalDateTime::from_local_micros(*micros);
    if (!local) {
        return std::unexpected(TimeError{TimeErrorCode::YearRange, 0});
    }
    return *local;
}

std::expected<ResolvedInstant, TimeError> TimeZone::to_instant(const LocalDateTime& local,
                                                               CivilPolicy policy) const noexcept {
    const std::int64_t wall = local.local_micros();
    if (kind_ != Kind::Provided) {
        const auto micros = instant_micros(wall, offset_seconds_);
        if (!micros) {
            return overflow();
        }
        return ResolvedInstant{Instant::from_micros(*micros), CivilKind::Unique};
    }

    // Every instant whose wall clock is `wall` lies within one day of it (offsets are below a day).
    // The offsets one day before and after are the offsets on either side of a transition, if any.
    const auto early = checked_sub(wall, kMicrosPerDay);
    const auto late = checked_add(wall, kMicrosPerDay);
    if (!early || !late) {
        return overflow();
    }
    const auto before = provider_->utc_offset_seconds(Instant::from_micros(*early));
    const auto after = provider_->utc_offset_seconds(Instant::from_micros(*late));
    if (!before) {
        return std::unexpected(before.error());
    }
    if (!after) {
        return std::unexpected(after.error());
    }
    const auto t_before = instant_micros(wall, *before);
    const auto t_after = instant_micros(wall, *after);
    if (!t_before || !t_after) {
        return overflow();
    }
    if (*before == *after) {
        return ResolvedInstant{Instant::from_micros(*t_before), CivilKind::Unique};
    }
    const Instant a = Instant::from_micros(*t_before);
    const Instant b = Instant::from_micros(*t_after);
    // A candidate is real only if the zone really has that offset at that instant.
    const auto offset_a = provider_->utc_offset_seconds(a);
    const auto offset_b = provider_->utc_offset_seconds(b);
    const bool a_real = offset_a && *offset_a == *before;
    const bool b_real = offset_b && *offset_b == *after;
    if (a_real != b_real) {
        return ResolvedInstant{a_real ? a : b, CivilKind::Unique};
    }
    const bool overlap = a_real && b_real;
    const CivilChoice choice = overlap ? policy.overlap : policy.gap;
    if (choice == CivilChoice::Reject) {
        return std::unexpected(TimeError{
            overlap ? TimeErrorCode::AmbiguousLocalTime : TimeErrorCode::NonexistentLocalTime, 0});
    }
    return ResolvedInstant{pick(a, b, choice), overlap ? CivilKind::Overlap : CivilKind::Gap};
}

} // namespace tessera::time
