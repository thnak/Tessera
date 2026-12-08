// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_time_input.hpp"

#include <string>
#include <utility>
#include <variant>

namespace tessera::ui::chart {

using tessera::time::time_error_name;
using tessera::time::TimeError;

namespace {

ChartTimeDiagnostic make(std::string_view code, std::string_view path, std::string message) {
    return ChartTimeDiagnostic{code, std::string(path), std::move(message)};
}

std::string describe(const TimeError& error) {
    return std::string(time_error_name(error.code)) + " at position " +
           std::to_string(error.position);
}

} // namespace

std::expected<tessera::time::TimeValue, ChartTimeDiagnostic>
chart_time_parse_value(std::string_view text, std::string_view path) {
    auto value = tessera::time::parse_time_value(text);
    if (!value) {
        return std::unexpected(
            make(kChartTimeParse, path, "not an ISO 8601 time: " + describe(value.error())));
    }
    return *value;
}

std::expected<tessera::time::Instant, ChartTimeDiagnostic>
chart_time_resolve_value(const tessera::time::TimeValue& value,
                         const std::optional<tessera::time::TimeZone>& axis_zone,
                         tessera::time::CivilPolicy policy, std::string_view path) {
    if (const auto* absolute = std::get_if<tessera::time::DateTimeOffset>(&value)) {
        return absolute->instant();
    }
    if (!axis_zone) {
        return std::unexpected(make(kChartTimeLocalWithoutZone, path,
                                    "a time without an offset needs the axis timeZone"));
    }
    const auto resolved =
        axis_zone->to_instant(std::get<tessera::time::LocalDateTime>(value), policy);
    if (!resolved) {
        return std::unexpected(make(kChartTimeParse, path,
                                    "wall-clock time cannot be placed in the axis zone: " +
                                        describe(resolved.error())));
    }
    return resolved->instant;
}

std::expected<tessera::time::Instant, ChartTimeDiagnostic>
chart_time_from_epoch(std::int64_t value, std::optional<tessera::time::EpochUnit> unit,
                      std::string_view path) {
    if (!unit) {
        return std::unexpected(make(kChartTimeEpochUnit, path,
                                    "a bare number needs a unit: epoch \"s\", \"ms\" or \"us\""));
    }
    const auto instant = tessera::time::Instant::from_epoch(value, *unit);
    if (!instant) {
        return std::unexpected(make(kChartTimeSpan, path, "epoch value does not fit a time range"));
    }
    return *instant;
}

ChartTimeZoneChoice chart_time_axis_zone(std::string_view id,
                                         const tessera::time::ZoneDatabase* database) {
    ChartTimeZoneChoice out;
    const auto zone = tessera::time::parse_time_zone(id, database);
    if (zone) {
        out.zone = *zone;
        return out;
    }
    out.diagnostic = make(kChartTimeZoneUnavailable, {},
                          "time zone \"" + std::string(id) + "\" is unavailable (" +
                              describe(zone.error()) + "); using UTC");
    return out;
}

std::optional<ChartTimeDiagnostic>
chart_time_check_order(std::span<const tessera::time::Instant> times, std::string_view path) {
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i] <= times[i - 1]) {
            return make(kChartTimeOrder, path,
                        "timestamp at index " + std::to_string(i) +
                            " is not after the previous one");
        }
    }
    return std::nullopt;
}

} // namespace tessera::ui::chart
