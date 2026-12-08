// SPDX-License-Identifier: MIT

#include "tessera/time/iso8601.hpp"
#include "tessera/time/zone_database.hpp"

namespace tessera::time {

std::expected<TimeZone, TimeError> parse_time_zone(std::string_view id,
                                                   const ZoneDatabase* database) {
    if (id.empty()) {
        return std::unexpected(TimeError{TimeErrorCode::Empty, 0});
    }
    if (id == "utc" || id == "UTC" || id == "Z") {
        return TimeZone::utc();
    }
    if (id.front() == '+' || id.front() == '-') {
        const auto minutes = parse_utc_offset(id);
        if (!minutes) {
            return std::unexpected(minutes.error());
        }
        const auto zone = TimeZone::fixed_offset(*minutes * 60);
        if (!zone) {
            return std::unexpected(TimeError{TimeErrorCode::OffsetRange, 0});
        }
        return *zone;
    }
    static const UnavailableZoneDatabase kUnavailable;
    const ZoneDatabase& source = database != nullptr ? *database : kUnavailable;
    return id == "local" ? source.local() : source.find(id);
}

} // namespace tessera::time
