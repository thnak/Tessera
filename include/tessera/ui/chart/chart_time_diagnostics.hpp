// SPDX-License-Identifier: MIT
//
// Diagnostic codes of the chart time model (docs/design/chart-time-model.md). The time helpers
// return them as data; wiring into ChartSpec validation comes later.

#pragma once

#include <string>
#include <string_view>

namespace tessera::ui::chart {

inline constexpr std::string_view kChartTimeZoneUnavailable = "TESSERA_CHART_TIME_ZONE_UNAVAILABLE";
inline constexpr std::string_view kChartTimeSpan = "TESSERA_CHART_TIME_SPAN";
inline constexpr std::string_view kChartTimeOrder = "TESSERA_CHART_TIME_ORDER";
inline constexpr std::string_view kChartTimeLocalWithoutZone =
    "TESSERA_CHART_TIME_LOCAL_WITHOUT_ZONE";
inline constexpr std::string_view kChartTimeEpochUnit = "TESSERA_CHART_TIME_EPOCH_UNIT";
inline constexpr std::string_view kChartTimeParse = "TESSERA_CHART_TIME_PARSE";

struct ChartTimeDiagnostic {
    std::string_view code; // one of the constants above
    std::string path;      // where in the record, as the caller names it; may be empty
    std::string message;   // one sentence for the developer
};

} // namespace tessera::ui::chart
