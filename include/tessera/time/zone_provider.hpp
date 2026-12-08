// SPDX-License-Identifier: MIT
//
// ZoneProvider: the seam for a zone with transitions (DST, historic changes). The only question it
// answers is "what is the UTC offset at this instant". Everything else (civil to instant, gap and
// overlap handling, ticks) is derived from that in time_zone.hpp. This module ships no provider;
// the OS provider or the ICU data lane implements it later.

#pragma once

#include "tessera/time/instant.hpp"
#include "tessera/time/time_error.hpp"

#include <cstdint>
#include <expected>

namespace tessera::time {

class ZoneProvider {
public:
    virtual ~ZoneProvider() = default;

    // Seconds east of UTC at `at` (|offset| below one day). The derived civil-to-instant logic
    // assumes at most one transition in any two-day window.
    [[nodiscard]] virtual std::expected<std::int32_t, TimeError>
    utc_offset_seconds(Instant at) const noexcept = 0;
};

} // namespace tessera::time
