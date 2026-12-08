// SPDX-License-Identifier: MIT
//
// Zone-aware time ticks (docs/design/chart-time-model.md sections 2 and 3). A new function beside
// chart_time_ticks (chart_scale.hpp), which keeps its UTC epoch-seconds behavior for existing
// callers.
//
// Units run continuously from microseconds through decades. The step is the smallest one whose
// nominal length times (target_ticks - 1) covers the span. Placement is in the zone's civil
// calendar.
//
// Day, Week (Monday), Month, Quarter, Year and Decade ticks sit at local midnight of the aligned
// civil date and are converted to Instants with the CivilPolicy, so a day is 23, 24 or 25 hours
// across a DST change.
//
// Shorter units are aligned to the local wall clock on each side of an offset change; ticks are a
// fixed length apart inside one offset segment, so a skipped hour has no tick and a repeated hour
// has two.
//
// Ticks are strictly increasing, inside the view, and never empty for a valid view.

#pragma once

#include "tessera/time/instant.hpp"
#include "tessera/time/time_zone.hpp"
#include "tessera/ui/chart/chart_time_view.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

enum class ChartTimeUnit : std::uint8_t {
    Microsecond,
    Millisecond,
    Second,
    Minute,
    Hour,
    Day,
    Week,
    Month,
    Quarter,
    Year,
    Decade,
};

struct ChartTimeStep {
    ChartTimeUnit unit = ChartTimeUnit::Second;
    std::int64_t count = 1; // e.g. 5 Minute, 2 Month, 20 Decade

    friend constexpr bool operator==(const ChartTimeStep&, const ChartTimeStep&) noexcept = default;
};

struct ChartZonedTimeTicks {
    std::vector<tessera::time::Instant> ticks;
    ChartTimeStep step;
    int adjusted = 0; // ticks moved by the gap / overlap policy (a caller may warn)
    int rejected = 0; // ticks dropped because the policy was Reject
};

// A lowercase unit name ("microsecond" .. "decade") for label formatters and tests.
[[nodiscard]] std::string_view chart_time_unit_name(ChartTimeUnit unit) noexcept;

// The tick goal for an axis of `width_px` with at least `min_label_px` per label, clamped
// to 2..100.
[[nodiscard]] int chart_time_target_ticks(double width_px, double min_label_px) noexcept;

// Ticks over the view in the zone. target_ticks is a goal (clamped to 2..100): the result has at
// most about target_ticks + 1 ticks. A provider that reports an error is read as offset 0.
[[nodiscard]] ChartZonedTimeTicks chart_zoned_time_ticks(const ChartTimeView& view,
                                                         const tessera::time::TimeZone& zone,
                                                         int target_ticks = 6,
                                                         tessera::time::CivilPolicy policy = {});

} // namespace tessera::ui::chart
