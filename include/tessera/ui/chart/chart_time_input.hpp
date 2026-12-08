// SPDX-License-Identifier: MIT
//
// Declaring time data for a chart (docs/design/chart-time-model.md section 4): ISO 8601 strings,
// bare epoch numbers with an explicit unit, the axis time zone and the series order rule. Each
// helper returns a ChartTimeDiagnostic (TESSERA_CHART_TIME_*) instead of guessing.

#pragma once

#include "tessera/time/instant.hpp"
#include "tessera/time/iso8601.hpp"
#include "tessera/time/time_zone.hpp"
#include "tessera/time/zone_database.hpp"
#include "tessera/ui/chart/chart_time_diagnostics.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>

namespace tessera::ui::chart {

// An ISO 8601 string. A string with an offset is absolute, one without is a wall clock (needs a
// zone). TESSERA_CHART_TIME_PARSE with the byte position in the message on a malformed string.
[[nodiscard]] std::expected<tessera::time::TimeValue, ChartTimeDiagnostic>
chart_time_parse_value(std::string_view text, std::string_view path);

// The Instant of a parsed value. A wall clock is resolved in `axis_zone` with `policy`;
// without a zone it is TESSERA_CHART_TIME_LOCAL_WITHOUT_ZONE, and a time the zone cannot place
// (reject policy, overflow) is TESSERA_CHART_TIME_PARSE.
[[nodiscard]] std::expected<tessera::time::Instant, ChartTimeDiagnostic>
chart_time_resolve_value(const tessera::time::TimeValue& value,
                         const std::optional<tessera::time::TimeZone>& axis_zone,
                         tessera::time::CivilPolicy policy, std::string_view path);

// A bare number needs a stated unit: nullopt is TESSERA_CHART_TIME_EPOCH_UNIT; a value that does
// not fit an Instant is TESSERA_CHART_TIME_SPAN.
[[nodiscard]] std::expected<tessera::time::Instant, ChartTimeDiagnostic>
chart_time_from_epoch(std::int64_t value, std::optional<tessera::time::EpochUnit> unit,
                      std::string_view path);

struct ChartTimeZoneChoice {
    tessera::time::TimeZone zone;
    std::optional<ChartTimeDiagnostic> diagnostic;
};

// The axis zone for a timeZone string. When the zone cannot be had (local or a named id with no
// provider, or an invalid id) the chart falls back to UTC and reports
// TESSERA_CHART_TIME_ZONE_UNAVAILABLE.
[[nodiscard]] ChartTimeZoneChoice chart_time_axis_zone(std::string_view id,
                                                       const tessera::time::ZoneDatabase* database);

// Series timestamps must increase strictly. TESSERA_CHART_TIME_ORDER names the first index that
// is not after its predecessor.
[[nodiscard]] std::optional<ChartTimeDiagnostic>
chart_time_check_order(std::span<const tessera::time::Instant> times, std::string_view path);

} // namespace tessera::ui::chart
