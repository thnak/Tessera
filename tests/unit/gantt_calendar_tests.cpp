// SPDX-License-Identifier: MIT
//
// Gantt working-day calendar, non-working shading spans and the timeline header cells (day to year,
// zone-aware, DST), the pixel-width scale choice and the today marker.

#include "gantt_test_support.hpp"
#include "tessera/ui/chart/gantt_calendar.hpp"
#include "tessera/ui/chart/gantt_timeline.hpp"

namespace {

using namespace tessera::gantt_test;
using namespace tessera::ui::chart;
using tessera::time::DateOnly;
using tessera::time::Instant;
using tessera::time::TimeZone;
using tessera::time_test::utc;

DateOnly date(std::int64_t y, int m, int d) {
    return *DateOnly::make(y, m, d);
}

void weekdays() {
    expect(gantt_weekday(date(1970, 1, 1)) == 4, "1970-01-01 was a Thursday");
    expect(gantt_weekday(date(2026, 1, 5)) == 1, "2026-01-05 is a Monday");
    expect(gantt_weekday(date(2026, 1, 4)) == 0, "2026-01-04 is a Sunday");
    expect(gantt_weekday(date(1969, 12, 31)) == 3, "a day before the epoch is a Wednesday");
}

void working_days() {
    const GanttCalendar plain = make_gantt_calendar(0x3E, {});
    expect(plain.is_working_day(date(2026, 1, 9)) && !plain.is_working_day(date(2026, 1, 10)),
           "Friday works, Saturday does not");
    const GanttCalendar cal =
        make_gantt_calendar(0x3E, {date(2026, 1, 8), date(2026, 1, 8), date(2026, 1, 6)});
    expect(cal.holidays.size() == 2 && cal.holidays[0] == date(2026, 1, 6),
           "holidays are sorted and unique");
    expect(!cal.is_working_day(date(2026, 1, 8)), "a holiday does not work");
    // Monday 5 -> 3 working days later skips the holidays on 6 and 8: 7, 9, 12.
    expect(gantt_add_working_days(cal, date(2026, 1, 5), 3) == date(2026, 1, 12),
           "three working days after Monday skip two holidays and the weekend");
    expect(gantt_add_working_days(cal, date(2026, 1, 12), -3) == date(2026, 1, 5),
           "and back again");
    expect(gantt_add_working_days(cal, date(2026, 1, 5), 0) == date(2026, 1, 5), "zero days stays");
    expect(!gantt_add_working_days(make_gantt_calendar(0, {}), date(2026, 1, 5), 1),
           "a calendar with no working weekday cannot step");
    // [Mon 5, Mon 12): working Mon..Fri = 5, minus the holidays on 6 and 8.
    expect(gantt_working_days_between(cal, date(2026, 1, 5), date(2026, 1, 12)) == 3,
           "working days between two Mondays");
    expect(gantt_working_days_between(cal, date(2026, 1, 12), date(2026, 1, 5)) == -3,
           "reversed is negative");
    expect(gantt_working_days_between(plain, date(2026, 1, 5),
                                      *DateOnly::from_days_since_epoch(
                                          date(2026, 1, 5).days_since_epoch() + 7 * 52 + 2)) ==
               52 * 5 + 2,
           "52 weeks and two days");
    expect(gantt_working_days_between(plain, date(2026, 1, 3), date(2026, 1, 5)) == 0,
           "a weekend has no working days");
}

void shading() {
    const GanttCalendar plain = make_gantt_calendar(0x3E, {});
    const ChartTimeView view{day(0), 14 * kDay};
    const auto spans = gantt_non_working_spans(plain, view, TimeZone::utc());
    expect(spans.size() == 2 && spans[0].start == day(5) && spans[0].end == day(7) &&
               spans[1].start == day(12) && spans[1].end == day(14),
           "two weekends in two weeks");
    const GanttCalendar friday_off = make_gantt_calendar(0x3E, {date(2026, 1, 9)});
    const auto merged = gantt_non_working_spans(friday_off, view, TimeZone::utc());
    expect(merged.size() == 2 && merged[0].start == day(4) && merged[0].end == day(7),
           "a Friday holiday merges into the weekend");
    const ChartTimeView mid{day(5).plus_micros(6 * tessera::time::kMicrosPerHour).value(),
                            3 * kDay};
    const auto clipped = gantt_non_working_spans(plain, mid, TimeZone::utc());
    expect(clipped.size() == 1 && clipped[0].start == mid.origin && clipped[0].end == day(7),
           "a span is clipped to the view");
    const auto plus7 = TimeZone::fixed_offset(7 * 3600);
    const auto local = gantt_non_working_spans(plain, ChartTimeView{day(0), 14 * kDay}, *plus7);
    expect(!local.empty() &&
               local[0].start == day(5).plus_micros(-7 * tessera::time::kMicrosPerHour).value(),
           "weekends start at local midnight in +07:00");
}

void cells() {
    const ChartTimeView q1{utc(2026, 1, 15), 86 * kDay}; // to 2026-04-10
    const TimeZone zone = TimeZone::utc();
    const auto months = gantt_timeline_cells(q1, GanttScale::Month, zone);
    expect(months.size() == 4 && months[0].start == utc(2026, 1, 1) &&
               months[0].end == utc(2026, 2, 1) && months[3].start == utc(2026, 4, 1),
           "January to April month cells, the first starting before the view");
    expect(months[1].date == date(2026, 2, 1) && months[1].unit == GanttScale::Month,
           "cell date and unit");
    const auto quarters = gantt_timeline_cells(q1, GanttScale::Quarter, zone);
    expect(quarters.size() == 2 && quarters[1].start == utc(2026, 4, 1), "two quarters");
    const auto years =
        gantt_timeline_cells(ChartTimeView{utc(2025, 6, 1), 400 * kDay}, GanttScale::Year, zone);
    expect(years.size() == 2 && years[1].start == utc(2026, 1, 1), "two year cells");
    const auto weeks =
        gantt_timeline_cells(ChartTimeView{day(2), 14 * kDay}, GanttScale::Week, zone);
    expect(weeks.size() == 3 && weeks[0].start == day(0) && weeks[1].start == day(7) &&
               weeks[0].date == date(2026, 1, 5),
           "weeks start on Monday");
    const auto days = gantt_timeline_cells(ChartTimeView{day(0), 5 * kDay}, GanttScale::Day, zone);
    expect(days.size() == 5 && days[4].end == day(5), "five day cells");
    const auto plus7 = TimeZone::fixed_offset(7 * 3600);
    const auto offset_days =
        gantt_timeline_cells(ChartTimeView{day(0), 2 * kDay}, GanttScale::Day, *plus7);
    expect(offset_days.size() == 3 &&
               offset_days[1].start ==
                   day(1).plus_micros(-7 * tessera::time::kMicrosPerHour).value(),
           "day cells sit at +07:00 midnight (the first begins before the view)");
}

void dst_cells() {
    const tessera::time_test::FakeDstProvider dst;
    const TimeZone zone = TimeZone::provided(dst);
    // 2026-03-07 .. 03-10 around the spring-forward on 03-08 (America-style, -05:00 to -04:00).
    const ChartTimeView view{utc(2026, 3, 7, 12), 3 * kDay};
    const auto days = gantt_timeline_cells(view, GanttScale::Day, zone);
    bool found = false;
    for (const auto& c : days) {
        if (c.date == date(2026, 3, 8)) {
            found = true;
            const auto len = c.start.micros_until(c.end);
            expect(len && *len == 23 * tessera::time::kMicrosPerHour,
                   "the spring-forward day cell is 23 hours");
        }
    }
    expect(found, "the transition day has a cell");
    for (std::size_t i = 1; i < days.size(); ++i) {
        expect(days[i - 1].end == days[i].start, "cells tile without gaps");
    }
}

void scale_and_today() {
    const ChartTimeView view{day(0), 30 * kDay};
    expect(gantt_scale_for_pixels(view, 900.0, 20.0) == GanttScale::Day, "30 px days fit");
    expect(gantt_scale_for_pixels(view, 300.0, 20.0) == GanttScale::Week, "10 px days need weeks");
    expect(gantt_scale_for_pixels(view, 40.0, 20.0) == GanttScale::Month,
           "1.3 px days and 9 px weeks need months");
    expect(gantt_scale_for_pixels(view, 10.0, 20.0) == GanttScale::Quarter,
           "3 px months need quarters");
    expect(gantt_scale_for_pixels(view, 1.0, 20.0) == GanttScale::Year, "nothing fits: year");
    expect(gantt_scale_for_pixels(view, 0.0, 20.0) == GanttScale::Year, "zero width is year");
    const auto x = gantt_today_x(view, day(15), 300.0);
    expect(x && *x == 150.0, "today at the middle");
    expect(!gantt_today_x(view, day(31), 300.0) && !gantt_today_x(view, day(-1), 300.0),
           "today outside the view has no marker");
}

} // namespace

int main() {
    weekdays();
    working_days();
    shading();
    cells();
    dst_cells();
    scale_and_today();
    return tessera::time_test::finish("gantt_calendar");
}
