// SPDX-License-Identifier: MIT

#include "tessera/time/local_date_time.hpp"
#include "tessera/ui/chart/gantt_calendar.hpp"
#include "tessera/ui/chart/gantt_timeline.hpp"

namespace tessera::ui::chart {

namespace {

using tessera::time::DateOnly;
using tessera::time::LocalDateTime;

std::optional<DateOnly> align_to_unit(DateOnly d, GanttScale unit) {
    switch (unit) {
    case GanttScale::Day:
        return d;
    case GanttScale::Week: {
        const int since_monday = (gantt_weekday(d) + 6) % 7;
        return DateOnly::from_days_since_epoch(d.days_since_epoch() - since_monday);
    }
    case GanttScale::Month:
        return DateOnly::make(d.year(), d.month(), 1);
    case GanttScale::Quarter:
        return DateOnly::make(d.year(), ((d.month() - 1) / 3) * 3 + 1, 1);
    case GanttScale::Year:
        return DateOnly::make(d.year(), 1, 1);
    }
    return std::nullopt;
}

std::optional<DateOnly> next_cell(DateOnly d, GanttScale unit) {
    const auto add_months = [&](int months) -> std::optional<DateOnly> {
        const std::int64_t index =
            static_cast<std::int64_t>(d.year()) * 12 + (d.month() - 1) + months;
        const std::int64_t year = tessera::time::floor_div(index, 12);
        const int month = static_cast<int>(tessera::time::floor_mod(index, 12)) + 1;
        return DateOnly::make(year, month, 1);
    };
    switch (unit) {
    case GanttScale::Day:
        return DateOnly::from_days_since_epoch(d.days_since_epoch() + 1);
    case GanttScale::Week:
        return DateOnly::from_days_since_epoch(d.days_since_epoch() + 7);
    case GanttScale::Month:
        return add_months(1);
    case GanttScale::Quarter:
        return add_months(3);
    case GanttScale::Year:
        return add_months(12);
    }
    return std::nullopt;
}

} // namespace

std::vector<GanttTimelineCell> gantt_timeline_cells(const ChartTimeView& view, GanttScale unit,
                                                    const tessera::time::TimeZone& zone) {
    std::vector<GanttTimelineCell> cells;
    const auto local = zone.to_local(view.origin);
    if (!local) {
        return cells;
    }
    std::optional<DateOnly> current = align_to_unit(local->date(), unit);
    const tessera::time::Instant view_end = view.end();
    while (current && cells.size() < kMaxGanttCells) {
        const auto start = zone.to_instant(LocalDateTime::from_date(*current));
        const auto next = next_cell(*current, unit);
        if (!start || !next) {
            break;
        }
        const auto end = zone.to_instant(LocalDateTime::from_date(*next));
        if (!end || start->instant >= view_end) {
            break;
        }
        if (end->instant > view.origin) {
            cells.push_back({start->instant, end->instant, *current, unit});
        }
        current = next;
    }
    return cells;
}

GanttScale gantt_scale_for_pixels(const ChartTimeView& view, double width_px,
                                  double min_cell_px) noexcept {
    constexpr double kDays[] = {1.0, 7.0, 30.0, 91.0, 365.0};
    constexpr GanttScale kScales[] = {GanttScale::Day, GanttScale::Week, GanttScale::Month,
                                      GanttScale::Quarter, GanttScale::Year};
    const double span_days =
        static_cast<double>(view.span_us) / static_cast<double>(tessera::time::kMicrosPerDay);
    if (!(span_days > 0.0) || !(width_px > 0.0)) {
        return GanttScale::Year;
    }
    for (int i = 0; i < 5; ++i) {
        if (width_px * kDays[i] / span_days >= min_cell_px) {
            return kScales[i];
        }
    }
    return GanttScale::Year;
}

std::optional<double> gantt_today_x(const ChartTimeView& view, tessera::time::Instant now,
                                    double width_px) noexcept {
    if (!view.contains(now)) {
        return std::nullopt;
    }
    return view.to_pixel(now, width_px);
}

} // namespace tessera::ui::chart
