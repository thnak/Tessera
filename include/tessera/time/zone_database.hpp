// SPDX-License-Identifier: MIT
//
// ZoneDatabase: the seam for named zones ("Asia/Ho_Chi_Minh") and the system local zone. NOT
// implemented in this module: UnavailableZoneDatabase answers every lookup with ZoneUnavailable,
// and a null database pointer behaves the same. parse_time_zone turns an axis timeZone string into
// a TimeZone: "utc" / "UTC" / "Z" and "[+-]HH:MM" work without a database, "local" and any other id
// need one.

#pragma once

#include "tessera/time/time_error.hpp"
#include "tessera/time/time_zone.hpp"

#include <expected>
#include <string_view>

namespace tessera::time {

class ZoneDatabase {
public:
    virtual ~ZoneDatabase() = default;

    [[nodiscard]] virtual std::expected<TimeZone, TimeError> find(std::string_view id) const = 0;
    [[nodiscard]] virtual std::expected<TimeZone, TimeError> local() const = 0;
};

class UnavailableZoneDatabase final : public ZoneDatabase {
public:
    [[nodiscard]] std::expected<TimeZone, TimeError> find(std::string_view) const override {
        return std::unexpected(TimeError{TimeErrorCode::ZoneUnavailable, 0});
    }
    [[nodiscard]] std::expected<TimeZone, TimeError> local() const override {
        return std::unexpected(TimeError{TimeErrorCode::ZoneUnavailable, 0});
    }
};

[[nodiscard]] std::expected<TimeZone, TimeError> parse_time_zone(std::string_view id,
                                                                 const ZoneDatabase* database);

} // namespace tessera::time
