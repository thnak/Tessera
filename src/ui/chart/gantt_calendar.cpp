// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/gantt_calendar.hpp"
#include "tessera/ui/chart/gantt_timeline.hpp"

#include <algorithm>
#include <bit>

namespace tessera::ui::chart {

namespace {

using tessera::time::DateOnly;

bool weekday_works(std::uint8_t mask, std::int64_t days_since_epoch) noexcept {
    const auto weekday = static_cast<int>(tessera::time::floor_mod(days_since_epoch + 4, 7));
    return ((mask >> weekday) & 1U) != 0U;
}

} // namespace

int gantt_weekday(DateOnly date) noexcept {
    return static_cast<int>(tessera::time::floor_mod(date.days_since_epoch() + 4, 7));
}

bool GanttCalendar::is_working_day(DateOnly date) const noexcept {
    return weekday_works(working_weekdays, date.days_since_epoch()) &&
           !std::binary_search(holidays.begin(), holidays.end(), date);
}

GanttCalendar make_gantt_calendar(std::uint8_t working_weekdays, std::vector<DateOnly> holidays) {
    std::sort(holidays.begin(), holidays.end());
    holidays.erase(std::unique(holidays.begin(), holidays.end()), holidays.end());
    GanttCalendar calendar;
    calendar.working_weekdays = static_cast<std::uint8_t>(working_weekdays & 0x7FU);
    calendar.holidays = std::move(holidays);
    return calendar;
}

std::optional<DateOnly> gantt_add_working_days(const GanttCalendar& calendar, DateOnly from,
                                               std::int64_t n) {
    if (n == 0) {
        return from;
    }
    if (calendar.working_weekdays == 0) {
        return std::nullopt;
    }
    const std::int64_t step = n > 0 ? 1 : -1;
    std::int64_t remaining = n > 0 ? n : -n;
    // At most seven days per requested working day plus one stretch per holiday.
    std::int64_t budget = 7 * (remaining + static_cast<std::int64_t>(calendar.holidays.size())) + 7;
    std::int64_t day = from.days_since_epoch();
    while (remaining > 0 && budget-- > 0) {
        day += step;
        const auto date = DateOnly::from_days_since_epoch(day);
        if (!date) {
            return std::nullopt;
        }
        if (calendar.is_working_day(*date)) {
            --remaining;
        }
    }
    return remaining == 0 ? DateOnly::from_days_since_epoch(day) : std::nullopt;
}

std::int64_t gantt_working_days_between(const GanttCalendar& calendar, DateOnly a, DateOnly b) {
    std::int64_t lo = a.days_since_epoch();
    std::int64_t hi = b.days_since_epoch();
    std::int64_t sign = 1;
    if (hi < lo) {
        std::swap(lo, hi);
        sign = -1;
    }
    const std::int64_t days = hi - lo;
    const std::int64_t weeks = days / 7;
    std::int64_t count = weeks * std::popcount(static_cast<unsigned>(calendar.working_weekdays));
    for (std::int64_t d = lo + weeks * 7; d < hi; ++d) {
        count += weekday_works(calendar.working_weekdays, d) ? 1 : 0;
    }
    const auto first = std::lower_bound(
        calendar.holidays.begin(), calendar.holidays.end(), lo,
        [](const DateOnly& h, std::int64_t day) { return h.days_since_epoch() < day; });
    for (auto it = first; it != calendar.holidays.end() && it->days_since_epoch() < hi; ++it) {
        count -= weekday_works(calendar.working_weekdays, it->days_since_epoch()) ? 1 : 0;
    }
    return sign * count;
}

std::vector<GanttSpan> gantt_non_working_spans(const GanttCalendar& calendar,
                                               const ChartTimeView& view,
                                               const tessera::time::TimeZone& zone) {
    std::vector<GanttSpan> spans;
    const std::vector<GanttTimelineCell> days = gantt_timeline_cells(view, GanttScale::Day, zone);
    if (days.size() >= kMaxGanttCells) {
        return spans;
    }
    const tessera::time::Instant view_end = view.end();
    for (const GanttTimelineCell& day : days) {
        if (calendar.is_working_day(day.date)) {
            continue;
        }
        const tessera::time::Instant start = std::max(day.start, view.origin);
        const tessera::time::Instant end = std::min(day.end, view_end);
        if (!spans.empty() && spans.back().end == start) {
            spans.back().end = end;
        } else {
            spans.push_back({start, end});
        }
    }
    return spans;
}

} // namespace tessera::ui::chart
