// SPDX-License-Identifier: MIT
//
// Declaring chart time data: ISO strings, epoch numbers with a unit, the axis zone fallback, series
// order. Every TESSERA_CHART_TIME_* code is produced by a test.

#include "tessera/ui/chart/chart_time_input.hpp"
#include "time_test_support.hpp"

#include <variant>
#include <vector>

namespace {

using namespace tessera::ui::chart;
using tessera::time::CivilChoice;
using tessera::time::EpochUnit;
using tessera::time::Instant;
using tessera::time::TimeZone;
using tessera::time::UnavailableZoneDatabase;
using tessera::time_test::expect;
using tessera::time_test::FakeDstProvider;
using tessera::time_test::utc;

void parse_codes() {
    const auto good = chart_time_parse_value("2026-12-08T10:00:00+07:00", "series[0].data[3]");
    expect(good && std::holds_alternative<tessera::time::DateTimeOffset>(*good),
           "an absolute string");
    const auto bad = chart_time_parse_value("2026-12-08 10:00", "series[0].data[3]");
    expect(!bad && bad.error().code == kChartTimeParse && bad.error().path == "series[0].data[3]" &&
               bad.error().message.find("position 10") != std::string::npos,
           "TESSERA_CHART_TIME_PARSE carries the record path and the byte position");
    expect(kChartTimeParse == "TESSERA_CHART_TIME_PARSE" &&
               kChartTimeSpan == "TESSERA_CHART_TIME_SPAN" &&
               kChartTimeOrder == "TESSERA_CHART_TIME_ORDER" &&
               kChartTimeZoneUnavailable == "TESSERA_CHART_TIME_ZONE_UNAVAILABLE" &&
               kChartTimeLocalWithoutZone == "TESSERA_CHART_TIME_LOCAL_WITHOUT_ZONE" &&
               kChartTimeEpochUnit == "TESSERA_CHART_TIME_EPOCH_UNIT",
           "stable code strings");
}

void local_values_need_a_zone() {
    const auto local = chart_time_parse_value("2026-12-08T10:00:00", "p");
    expect(local.has_value(), "a string without an offset parses as a wall clock");
    const auto none = chart_time_resolve_value(*local, std::nullopt, {}, "series[1].data[0]");
    expect(!none && none.error().code == kChartTimeLocalWithoutZone &&
               none.error().path == "series[1].data[0]",
           "TESSERA_CHART_TIME_LOCAL_WITHOUT_ZONE without an axis zone");
    const auto plus7 = chart_time_resolve_value(*local, *TimeZone::fixed_offset(7 * 3600), {}, "p");
    expect(plus7 && *plus7 == utc(2026, 12, 8, 3), "a wall clock resolves in the axis zone");
    const auto absolute = chart_time_parse_value("2026-12-08T03:00:00Z", "p");
    expect(chart_time_resolve_value(*absolute, std::nullopt, {}, "p") == utc(2026, 12, 8, 3),
           "an absolute value needs no zone");

    const FakeDstProvider provider;
    const auto skipped = chart_time_parse_value("2026-03-08T02:30:00", "p");
    const TimeZone zone = TimeZone::provided(provider);
    expect(chart_time_resolve_value(*skipped, zone, {}, "p") == utc(2026, 3, 8, 7, 30),
           "a gap resolves with the default policy");
    const auto rejected =
        chart_time_resolve_value(*skipped, zone, {CivilChoice::Reject, CivilChoice::Earlier}, "p");
    expect(!rejected && rejected.error().code == kChartTimeParse,
           "a rejected gap is a parse diagnostic");
}

void epoch_numbers() {
    const auto missing = chart_time_from_epoch(1796698800, std::nullopt, "series[0].data[0]");
    expect(!missing && missing.error().code == kChartTimeEpochUnit, "a bare number needs a unit");
    expect(chart_time_from_epoch(1796698800, EpochUnit::Seconds, "p") == utc(2026, 12, 8, 3) &&
               chart_time_from_epoch(1796698800000, EpochUnit::Milliseconds, "p") ==
                   utc(2026, 12, 8, 3) &&
               chart_time_from_epoch(1796698800000000, EpochUnit::Microseconds, "p") ==
                   utc(2026, 12, 8, 3),
           "s, ms and us name the same instant");
    const auto overflow = chart_time_from_epoch(INT64_MAX, EpochUnit::Seconds, "p");
    expect(!overflow && overflow.error().code == kChartTimeSpan,
           "an epoch value that does not fit");
}

void axis_zone_fallback() {
    const UnavailableZoneDatabase unavailable;
    const auto utc_choice = chart_time_axis_zone("utc", nullptr);
    expect(!utc_choice.diagnostic && utc_choice.zone.kind() == TimeZone::Kind::Utc, "utc");
    const auto fixed = chart_time_axis_zone("+07:00", nullptr);
    expect(!fixed.diagnostic && fixed.zone.kind() == TimeZone::Kind::FixedOffset, "a fixed offset");
    const auto named = chart_time_axis_zone("Asia/Ho_Chi_Minh", &unavailable);
    expect(named.diagnostic && named.diagnostic->code == kChartTimeZoneUnavailable &&
               named.zone.kind() == TimeZone::Kind::Utc,
           "a named zone with no provider falls back to UTC and reports it");
    const auto local = chart_time_axis_zone("local", nullptr);
    expect(local.diagnostic && local.diagnostic->code == kChartTimeZoneUnavailable &&
               local.zone.kind() == TimeZone::Kind::Utc,
           "local with no provider falls back to UTC");
    const auto nonsense = chart_time_axis_zone("+99:99", nullptr);
    expect(nonsense.diagnostic && nonsense.zone.kind() == TimeZone::Kind::Utc, "an invalid offset");
}

void series_order() {
    const std::vector<Instant> ok = {utc(2026, 1, 1), utc(2026, 1, 2), utc(2026, 1, 3)};
    expect(!chart_time_check_order(ok, "series[0]") && !chart_time_check_order({}, "p"),
           "increasing");
    const std::vector<Instant> duplicate = {utc(2026, 1, 1), utc(2026, 1, 2), utc(2026, 1, 2)};
    const auto dup = chart_time_check_order(duplicate, "series[0]");
    expect(dup && dup->code == kChartTimeOrder && dup->path == "series[0]" &&
               dup->message.find("index 2") != std::string::npos,
           "a duplicate names its index");
    const std::vector<Instant> back = {utc(2026, 1, 3), utc(2026, 1, 2)};
    expect(chart_time_check_order(back, "p").has_value(), "decreasing");
    // Mixed offsets are one timeline: 10:00+07:00 then 04:00Z is strictly later.
    const auto first = chart_time_resolve_value(
        *chart_time_parse_value("2026-12-08T10:00:00+07:00", "p"), std::nullopt, {}, "p");
    const auto second = chart_time_resolve_value(
        *chart_time_parse_value("2026-12-08T04:00:00Z", "p"), std::nullopt, {}, "p");
    const std::vector<Instant> mixed = {*first, *second};
    expect(!chart_time_check_order(mixed, "p"), "mixed offsets inside one series are allowed");
}

} // namespace

int main() {
    parse_codes();
    local_values_need_a_zone();
    epoch_numbers();
    axis_zone_fallback();
    series_order();
    return tessera::time_test::finish("chart_time_input");
}
