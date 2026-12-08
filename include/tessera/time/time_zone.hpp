// SPDX-License-Identifier: MIT
//
// TimeZone: a value naming how an Instant maps to a wall clock. Implemented here: Utc and a fixed
// offset. A zone backed by a ZoneProvider (DST, named zones) is supported through the provider seam
// (zone_provider.hpp, zone_database.hpp); no provider ships in this module.
//
// civil -> instant is not a function across a transition: a wall time can be skipped (spring
// forward, a gap) or repeated (fall back, an overlap). CivilPolicy chooses: Earlier or Later pick
// the smaller or larger of the candidate instants, Reject returns an error. Defaults follow
// docs/design/chart-time-model.md: Later for a gap, Earlier for an overlap.

#pragma once

#include "tessera/time/instant.hpp"
#include "tessera/time/local_date_time.hpp"
#include "tessera/time/time_error.hpp"
#include "tessera/time/zone_provider.hpp"

#include <cstdint>
#include <expected>
#include <optional>

namespace tessera::time {

enum class CivilChoice : std::uint8_t { Earlier, Later, Reject };

struct CivilPolicy {
    CivilChoice gap = CivilChoice::Later;
    CivilChoice overlap = CivilChoice::Earlier;
};

enum class CivilKind : std::uint8_t { Unique, Gap, Overlap };

struct ResolvedInstant {
    Instant instant;
    CivilKind kind = CivilKind::Unique; // Gap or Overlap: a policy decided, the caller may warn
};

class TimeZone {
public:
    enum class Kind : std::uint8_t { Utc, FixedOffset, Provided };

    TimeZone() noexcept = default; // Utc

    [[nodiscard]] static TimeZone utc() noexcept {
        return {};
    }
    // Seconds east of UTC, strictly between -86400 and 86400.
    [[nodiscard]] static std::optional<TimeZone> fixed_offset(std::int32_t seconds) noexcept;
    // Non-owning: `provider` must outlive every copy of the zone.
    [[nodiscard]] static TimeZone provided(const ZoneProvider& provider) noexcept;

    [[nodiscard]] Kind kind() const noexcept {
        return kind_;
    }
    [[nodiscard]] bool has_constant_offset() const noexcept {
        return kind_ != Kind::Provided;
    }

    [[nodiscard]] std::expected<std::int32_t, TimeError>
    offset_seconds_at(Instant at) const noexcept;
    [[nodiscard]] std::expected<LocalDateTime, TimeError> to_local(Instant at) const noexcept;
    [[nodiscard]] std::expected<ResolvedInstant, TimeError>
    to_instant(const LocalDateTime& local, CivilPolicy policy = {}) const noexcept;

private:
    Kind kind_ = Kind::Utc;
    std::int32_t offset_seconds_ = 0;
    const ZoneProvider* provider_ = nullptr;
};

} // namespace tessera::time
