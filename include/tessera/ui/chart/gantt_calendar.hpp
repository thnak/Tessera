// SPDX-License-Identifier: MIT
//
// Working-day calendar of a Gantt chart: which weekdays work, which dates are holidays, counting
// and stepping in working days, and the non-working spans (weekends and holidays) that the bar area
// shades. Days are civil dates in a zone; no clock.

#pragma once

#include "tessera/time/date_only.hpp"
#include "tessera/time/instant.hpp"
#include "tessera/time/time_zone.hpp"
#include "tessera/ui/chart/chart_time_view.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace tessera::ui::chart {

// Weekday numbers: 0 = Sunday .. 6 = Saturday.
[[nodiscard]] int gantt_weekday(tessera::time::DateOnly date) noexcept;

struct GanttCalendar {
    // Bit w is set when weekday w is a working day. The default is Monday to Friday.
    std::uint8_t working_weekdays = 0x3E;
    // Sorted and unique after make_gantt_calendar.
    std::vector<tessera::time::DateOnly> holidays;

    [[nodiscard]] bool is_working_day(tessera::time::DateOnly date) const noexcept;
};

// A calendar with the holidays sorted and de-duplicated.
[[nodiscard]] GanttCalendar make_gantt_calendar(std::uint8_t working_weekdays,
                                                std::vector<tessera::time::DateOnly> holidays);

// The date n working days after `from` (before it for a negative n; n = 0 is `from`). nullopt when
// the calendar has no working weekday or the result leaves the supported date range.
[[nodiscard]] std::optional<tessera::time::DateOnly>
gantt_add_working_days(const GanttCalendar& calendar, tessera::time::DateOnly from, std::int64_t n);

// Working days in [a, b); negative when b is before a. O(holidays in range), not O(days).
[[nodiscard]] std::int64_t gantt_working_days_between(const GanttCalendar& calendar,
                                                      tessera::time::DateOnly a,
                                                      tessera::time::DateOnly b);

struct GanttSpan {
    tessera::time::Instant start;
    tessera::time::Instant end;
};

// Maximum day cells a span or timeline query visits (a guard against an absurdly wide view).
inline constexpr std::size_t kMaxGanttCells = 4096;

// The non-working stretches inside the view in the zone's civil days, adjacent days merged, each
// clipped to the view. Empty when the view needs more than kMaxGanttCells days.
[[nodiscard]] std::vector<GanttSpan> gantt_non_working_spans(const GanttCalendar& calendar,
                                                             const ChartTimeView& view,
                                                             const tessera::time::TimeZone& zone);

} // namespace tessera::ui::chart
