// SPDX-License-Identifier: MIT
//
// The business-time scale: sessions per weekday, holidays, a zone, the compressed axis, its
// inverse and its ticks (docs/design/chart-time-model.md section 5).

#include "stock_test_support.hpp"
#include "tessera/ui/chart/stock_calendar.hpp"

using namespace tessera::test::stock;
using tessera::time::DateOnly;
using tessera::time::Instant;
using tessera::time::kMicrosPerHour;
using tessera::time::kMicrosPerMinute;

namespace {

// Monday to Friday, 09:00-12:00 and 13:00-15:00 local: five trading hours a day.
chart::StockCalendar lunch_calendar(tessera::time::TimeZone zone = {}) {
    chart::StockCalendar c;
    c.zone = zone;
    for (std::size_t day = 0; day < 5; ++day) {
        c.sessions[day] = {{540, 720}, {780, 900}};
    }
    return c;
}

void test_weekday() {
    expect(chart::stock_weekday(*DateOnly::make(1970, 1, 1)) == 3,
           "stock_calendar: 1970-01-01 is a Thursday");
    expect(chart::stock_weekday(*DateOnly::make(2026, 12, 7)) == 0,
           "stock_calendar: 2026-12-07 is a Monday");
    expect(chart::stock_weekday(*DateOnly::make(2026, 12, 4)) == 4 &&
               chart::stock_weekday(*DateOnly::make(2026, 12, 6)) == 6,
           "stock_calendar: Friday and Sunday");
    expect(chart::stock_weekday(*DateOnly::make(1969, 12, 31)) == 2,
           "stock_calendar: a date before 1970");
}

void test_validity() {
    expect(chart::stock_calendar_valid(lunch_calendar()), "stock_calendar: a valid calendar");
    expect(!chart::stock_calendar_valid({}), "stock_calendar: no session at all is invalid");
    auto bad = lunch_calendar();
    bad.sessions[0] = {{720, 540}};
    expect(!chart::stock_calendar_valid(bad), "stock_calendar: close before open is invalid");
    bad.sessions[0] = {{540, 720}, {700, 800}};
    expect(!chart::stock_calendar_valid(bad), "stock_calendar: overlapping sessions are invalid");
    bad.sessions[0] = {{0, 1441}};
    expect(!chart::stock_calendar_valid(bad), "stock_calendar: a session past midnight is invalid");
    auto simple = chart::StockCalendar::weekdays(540, 900);
    expect(chart::stock_calendar_valid(simple) && simple.sessions[4].size() == 1 &&
               simple.sessions[5].empty(),
           "stock_calendar: weekdays() fills Monday to Friday");
    const auto scale = chart::StockBusinessScale::make(bad, utc(2026, 12, 7), utc(2026, 12, 8));
    expect(!scale && scale.error() == chart::StockScaleError::InvalidCalendar,
           "stock_calendar: make refuses an invalid calendar");
}

void test_compressed_axis() {
    const auto scale = chart::StockBusinessScale::make(lunch_calendar(), utc(2026, 12, 4, 9),
                                                       utc(2026, 12, 7, 15));
    expect(scale.has_value() && scale->sessions().size() == 4,
           "stock_business_scale: Friday and Monday sessions");
    if (!scale) {
        return;
    }
    expect(scale->total_us() == 10 * kMicrosPerHour, "stock_business_scale: ten trading hours");
    expect(scale->offset_us(utc(2026, 12, 4, 9)) == 0 &&
               scale->offset_us(utc(2026, 12, 4, 11)) == 2 * kMicrosPerHour,
           "stock_business_scale: offset counts trading time");
    expect(scale->offset_us(utc(2026, 12, 4, 12, 30)) == 3 * kMicrosPerHour &&
               scale->offset_us(utc(2026, 12, 4, 13)) == 3 * kMicrosPerHour,
           "stock_business_scale: the lunch break takes no width");
    expect(scale->offset_us(utc(2026, 12, 5, 12)) == 5 * kMicrosPerHour &&
               scale->offset_us(utc(2026, 12, 6, 23)) == 5 * kMicrosPerHour,
           "stock_business_scale: the weekend takes no width");
    expect(scale->offset_us(utc(2026, 12, 7, 9, 30)) == 5 * kMicrosPerHour + 30 * kMicrosPerMinute,
           "stock_business_scale: Monday continues where Friday ended");
    expect(scale->offset_us(utc(2026, 12, 1)) == 0 &&
               scale->offset_us(utc(2026, 12, 20)) == scale->total_us(),
           "stock_business_scale: offsets clamp to the scale");
    expect(near(scale->to_unit(utc(2026, 12, 7, 15)), 1.0) &&
               near(scale->to_unit(utc(2026, 12, 4, 11)), 0.2),
           "stock_business_scale: to_unit");
}

void test_inverse() {
    const auto scale = chart::StockBusinessScale::make(lunch_calendar(), utc(2026, 12, 4, 9),
                                                       utc(2026, 12, 7, 15));
    if (!scale) {
        expect(false, "stock_business_scale: scale exists");
        return;
    }
    bool round_trip = true;
    for (const Instant t : {utc(2026, 12, 4, 9), utc(2026, 12, 4, 11, 17), utc(2026, 12, 4, 13, 1),
                            utc(2026, 12, 7, 9), utc(2026, 12, 7, 14, 59)}) {
        round_trip = round_trip && scale->instant_at_offset(scale->offset_us(t)) == t;
    }
    expect(round_trip, "stock_business_scale: the inverse returns an in-session instant");
    expect(scale->instant_at_offset(3 * kMicrosPerHour) == utc(2026, 12, 4, 13),
           "stock_business_scale: the end of a session maps to the next open");
    expect(scale->instant_at_offset(5 * kMicrosPerHour) == utc(2026, 12, 7, 9),
           "stock_business_scale: Friday's close maps to Monday's open");
    expect(scale->instant_at_offset(scale->total_us()) == utc(2026, 12, 7, 15) &&
               scale->instant_at_offset(-5) == utc(2026, 12, 4, 9) &&
               scale->instant_at_offset(scale->total_us() * 2) == utc(2026, 12, 7, 15),
           "stock_business_scale: the inverse clamps to the scale");
}

void test_holidays_and_errors() {
    auto cal = lunch_calendar();
    cal.holidays = {*DateOnly::make(2026, 12, 7)};
    const auto scale =
        chart::StockBusinessScale::make(cal, utc(2026, 12, 4, 9), utc(2026, 12, 7, 15));
    expect(scale && scale->total_us() == 5 * kMicrosPerHour,
           "stock_business_scale: a holiday has no sessions");
    expect(scale && scale->offset_us(utc(2026, 12, 7, 10)) == 5 * kMicrosPerHour,
           "stock_business_scale: holiday instants share the previous close offset");
    const auto none =
        chart::StockBusinessScale::make(cal, utc(2026, 12, 7, 9), utc(2026, 12, 7, 15));
    expect(!none && none.error() == chart::StockScaleError::NoSessions,
           "stock_business_scale: all holidays is an error");
    const auto sunday = chart::StockBusinessScale::make(lunch_calendar(), utc(2026, 12, 6, 9),
                                                        utc(2026, 12, 6, 15));
    expect(!sunday && sunday.error() == chart::StockScaleError::NoSessions,
           "stock_business_scale: a closed weekday is an error");
    const auto inverted =
        chart::StockBusinessScale::make(lunch_calendar(), utc(2026, 12, 8), utc(2026, 12, 7));
    expect(!inverted && inverted.error() == chart::StockScaleError::InvalidRange,
           "stock_business_scale: an inverted range is an error");
    const auto huge =
        chart::StockBusinessScale::make(lunch_calendar(), utc(1970, 1, 1), utc(2040, 1, 1));
    expect(!huge && huge.error() == chart::StockScaleError::TooManyDays,
           "stock_business_scale: the range is bounded");
}

void test_zone() {
    // 09:00 local at +07:00 is 02:00 UTC.
    const auto zone = tessera::time::TimeZone::fixed_offset(7 * 3600);
    const auto scale = chart::StockBusinessScale::make(lunch_calendar(*zone), utc(2026, 12, 7, 2),
                                                       utc(2026, 12, 7, 8));
    expect(scale && scale->sessions().front().open == utc(2026, 12, 7, 2) &&
               scale->sessions().front().close == utc(2026, 12, 7, 5) &&
               scale->sessions().back().close == utc(2026, 12, 7, 8),
           "stock_business_scale: sessions are read in the calendar zone");
    // 23:00 UTC on Sunday is already Monday 06:00 at +07:00: the Monday sessions apply.
    const auto early = chart::StockBusinessScale::make(lunch_calendar(*zone), utc(2026, 12, 6, 23),
                                                       utc(2026, 12, 7, 8));
    expect(early && early->total_us() == 5 * kMicrosPerHour,
           "stock_business_scale: the local day decides the weekday");
    // A midnight close.
    chart::StockCalendar night;
    night.sessions[0] = {{1200, 1440}};
    const auto late =
        chart::StockBusinessScale::make(night, utc(2026, 12, 7, 20), utc(2026, 12, 7, 23));
    expect(late && late->sessions().front().close == utc(2026, 12, 8),
           "stock_business_scale: 1440 is the next midnight");
}

void test_ticks() {
    const auto two = chart::StockBusinessScale::make(lunch_calendar(), utc(2026, 12, 4, 9),
                                                     utc(2026, 12, 7, 15));
    const auto t = two->ticks(6);
    expect(t.kind == chart::StockTickKind::SessionDay && t.ticks.size() == 2 &&
               t.ticks[0] == utc(2026, 12, 4, 9) && t.ticks[1] == utc(2026, 12, 7, 9),
           "stock_business_scale: ticks sit at the open of each trading day");
    const auto weeks = chart::StockBusinessScale::make(lunch_calendar(), utc(2026, 12, 7, 9),
                                                       utc(2026, 12, 18, 15));
    const auto thin = weeks->ticks(2);
    expect(thin.ticks.size() == 2 && thin.ticks[0] == utc(2026, 12, 7, 9) &&
               thin.ticks[1] == utc(2026, 12, 14, 9),
           "stock_business_scale: day ticks are thinned to the target");
    const auto day = chart::StockBusinessScale::make(lunch_calendar(), utc(2026, 12, 7, 9),
                                                     utc(2026, 12, 7, 15));
    const auto even = day->ticks(5);
    bool increasing = even.ticks.size() == 5 && even.kind == chart::StockTickKind::Even &&
                      even.ticks.front() == utc(2026, 12, 7, 9);
    for (std::size_t i = 1; i < even.ticks.size(); ++i) {
        increasing = increasing && even.ticks[i] > even.ticks[i - 1];
    }
    expect(increasing,
           "stock_business_scale: one day gets evenly spaced strictly increasing ticks");
}

} // namespace

int main() {
    test_weekday();
    test_validity();
    test_compressed_axis();
    test_inverse();
    test_holidays_and_errors();
    test_zone();
    test_ticks();
    return g_failures == 0 ? 0 : 1;
}
