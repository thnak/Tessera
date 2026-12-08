// SPDX-License-Identifier: MIT
//
// Zone-aware time ticks: step choice, civil placement in UTC, fixed-offset and fake-DST zones, gap
// and overlap policies for day ticks, and the zoom sweep (1 microsecond to 10,000 years and the
// full range): strictly increasing, non-empty, inside the view, bounded, exact integer mapping.

#include "tessera/ui/chart/chart_time_axis.hpp"
#include "time_test_support.hpp"

#include <cstdint>
#include <vector>

namespace {

using namespace tessera::ui::chart;
using tessera::time::CivilChoice;
using tessera::time::Instant;
using tessera::time::kMicrosPerHour;
using tessera::time::TimeZone;
using tessera::time_test::expect;
using tessera::time_test::FakeDstProvider;
using tessera::time_test::FakeStepProvider;
using tessera::time_test::utc;

ChartTimeView view_of(Instant origin, std::int64_t span) {
    return ChartTimeView{origin, span};
}

bool strictly_increasing_inside(const ChartZonedTimeTicks& ticks, const ChartTimeView& view) {
    if (ticks.ticks.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < ticks.ticks.size(); ++i) {
        if (!view.contains(ticks.ticks[i]) || (i > 0 && ticks.ticks[i] <= ticks.ticks[i - 1])) {
            return false;
        }
    }
    return true;
}

bool same_ticks(const std::vector<Instant>& a, const std::vector<Instant>& b) {
    return a == b;
}

void step_choice() {
    const TimeZone zone = TimeZone::utc();
    auto step_of = [&](std::int64_t span) {
        return chart_zoned_time_ticks(chart_time_clamp_view(utc(2026, 1, 1), span), zone, 6).step;
    };
    expect(step_of(8) == ChartTimeStep{ChartTimeUnit::Microsecond, 2}, "8 us -> 2 us");
    expect(step_of(3'600'000'000) == ChartTimeStep{ChartTimeUnit::Minute, 15},
           "1 hour -> 15 minutes");
    expect(step_of(86'400'000'000) == ChartTimeStep{ChartTimeUnit::Hour, 6}, "1 day -> 6 hours");
    expect(step_of(20 * 86'400'000'000) == ChartTimeStep{ChartTimeUnit::Week, 1},
           "20 days -> weeks");
    expect(step_of(365 * 86'400'000'000) == ChartTimeStep{ChartTimeUnit::Quarter, 1},
           "1 year -> quarters");
    expect(step_of(INT64_MAX) == ChartTimeStep{ChartTimeUnit::Decade, 10000},
           "the widest span -> 100,000-year steps");
    expect(chart_time_unit_name(ChartTimeUnit::Microsecond) == "microsecond" &&
               chart_time_unit_name(ChartTimeUnit::Decade) == "decade",
           "unit names");
    expect(chart_time_target_ticks(600, 100) == 6 && chart_time_target_ticks(10, 100) == 2 &&
               chart_time_target_ticks(1e9, 1) == 100 && chart_time_target_ticks(-5, 10) == 2 &&
               chart_time_target_ticks(100, 0) == 2,
           "target ticks from a pixel width");
}

void utc_placement() {
    const TimeZone zone = TimeZone::utc();
    // 2026-12-01 .. 12-21: weekly ticks on Mondays (12-07, 12-14, 12-21).
    const auto weeks =
        chart_zoned_time_ticks(view_of(utc(2026, 12, 1), 20 * 86'400'000'000), zone, 6);
    expect(weeks.step.unit == ChartTimeUnit::Week && weeks.ticks.size() == 3 &&
               weeks.ticks[0] == utc(2026, 12, 7) && weeks.ticks[1] == utc(2026, 12, 14) &&
               weeks.ticks[2] == utc(2026, 12, 21),
           "weeks start on Monday and the end is inclusive");
    // One year from 2026-01-01: quarter starts, 2027-01-01 included.
    const auto quarters =
        chart_zoned_time_ticks(view_of(utc(2026, 1, 1), 365 * 86'400'000'000), zone, 6);
    expect(quarters.ticks.size() == 5 && quarters.ticks[0] == utc(2026, 1, 1) &&
               quarters.ticks[1] == utc(2026, 4, 1) && quarters.ticks[2] == utc(2026, 7, 1) &&
               quarters.ticks[3] == utc(2026, 10, 1) && quarters.ticks[4] == utc(2027, 1, 1),
           "quarters align to Jan, Apr, Jul, Oct");
    // Years and decades align to multiples.
    const auto decades =
        chart_zoned_time_ticks(view_of(utc(1995, 1, 1), 60 * 31'556'952'000'000), zone, 6);
    expect(decades.step == ChartTimeStep{ChartTimeUnit::Decade, 2} &&
               decades.ticks.front() == utc(2000, 1, 1) &&
               decades.ticks.back() == utc(2040, 1, 1) && decades.ticks.size() == 3,
           "20-year steps land on 2000, 2020, 2040");
    // Ticks before 1970 and across year 0 (proleptic) stay on the grid.
    const auto bc =
        chart_zoned_time_ticks(view_of(utc(-100, 1, 1), 40 * 31'556'952'000'000), zone, 6);
    expect(strictly_increasing_inside(bc, view_of(utc(-100, 1, 1), 40 * 31'556'952'000'000)) &&
               bc.ticks.front() == utc(-100, 1, 1),
           "ticks before the common era");
    // A leap day sits between Feb and Mar monthly ticks.
    const auto months =
        chart_zoned_time_ticks(view_of(utc(2024, 1, 1), 150 * 86'400'000'000), zone, 6);
    expect(months.step.unit == ChartTimeUnit::Month && months.ticks.size() == 5 &&
               months.ticks[0] == utc(2024, 1, 1) && months.ticks[1] == utc(2024, 2, 1) &&
               months.ticks[2] == utc(2024, 3, 1) && months.ticks[4] == utc(2024, 5, 1) &&
               months.ticks[2].micros() - months.ticks[1].micros() == 29 * 86'400'000'000,
           "monthly ticks, with February 2024 29 days long");
}

void fixed_offset_placement() {
    const auto plus545 = TimeZone::fixed_offset(5 * 3600 + 45 * 60);
    // Even local hours: 06:00, 08:00, 10:00 local are 00:15Z, 02:15Z, 04:15Z.
    const auto hours =
        chart_zoned_time_ticks(view_of(utc(2026, 12, 8), 6 * kMicrosPerHour), *plus545, 6);
    expect(hours.step == ChartTimeStep{ChartTimeUnit::Hour, 2} && hours.ticks.size() == 3 &&
               hours.ticks[0] == utc(2026, 12, 8, 0, 15) &&
               hours.ticks[1] == utc(2026, 12, 8, 2, 15) &&
               hours.ticks[2] == utc(2026, 12, 8, 4, 15),
           "hour ticks sit on the local wall clock of a +05:45 zone");
    const auto plus7 = TimeZone::fixed_offset(7 * 3600);
    const auto days =
        chart_zoned_time_ticks(view_of(utc(2026, 12, 8, 12), 72 * kMicrosPerHour), *plus7, 6);
    expect(days.step == ChartTimeStep{ChartTimeUnit::Day, 1} && days.ticks.size() == 3 &&
               days.ticks[0] == utc(2026, 12, 8, 17) && days.ticks[2] == utc(2026, 12, 10, 17) &&
               days.adjusted == 0 && days.rejected == 0,
           "day ticks are local midnights (17:00Z at +07:00)");
}

void dst_placement() {
    const FakeDstProvider provider;
    const TimeZone zone = TimeZone::provided(provider);
    // Four days around the 2026-03-08 spring forward: local midnights are 23 hours apart across it.
    const auto days =
        chart_zoned_time_ticks(view_of(utc(2026, 3, 7, 12), 96 * kMicrosPerHour), zone, 6);
    expect(days.step == ChartTimeStep{ChartTimeUnit::Day, 1} && days.ticks.size() == 4 &&
               days.ticks[0] == utc(2026, 3, 8, 5) && days.ticks[1] == utc(2026, 3, 9, 4) &&
               days.ticks[2] == utc(2026, 3, 10, 4) && days.ticks[3] == utc(2026, 3, 11, 4),
           "a day is 23 hours long across spring forward");
    expect(days.ticks[1].micros() - days.ticks[0].micros() == 23 * kMicrosPerHour &&
               days.adjusted == 0,
           "and midnights need no policy");
    // Fall back on 2026-11-01: the day lasts 25 hours.
    const auto fall =
        chart_zoned_time_ticks(view_of(utc(2026, 10, 31, 12), 96 * kMicrosPerHour), zone, 6);
    expect(fall.ticks.size() == 4 && fall.ticks[0] == utc(2026, 11, 1, 4) &&
               fall.ticks[1] == utc(2026, 11, 2, 5),
           "a day is 25 hours long across fall back");
    expect(fall.ticks[1].micros() - fall.ticks[0].micros() == 25 * kMicrosPerHour, "25 hours");

    // Two-hour ticks over the spring-forward morning: 02:00 local does not exist.
    const auto hours =
        chart_zoned_time_ticks(view_of(utc(2026, 3, 8, 4), 6 * kMicrosPerHour), zone, 6);
    expect(hours.step == ChartTimeStep{ChartTimeUnit::Hour, 2} && hours.ticks.size() == 3 &&
               hours.ticks[0] == utc(2026, 3, 8, 5) && hours.ticks[1] == utc(2026, 3, 8, 8) &&
               hours.ticks[2] == utc(2026, 3, 8, 10),
           "00:00, 04:00, 06:00 local; the skipped 02:00 has no tick");
    // Hourly ticks over the repeated hour: 01:00 appears twice, one hour apart.
    const auto repeated =
        chart_zoned_time_ticks(view_of(utc(2026, 11, 1, 3), 5 * kMicrosPerHour), zone, 6);
    expect(
        repeated.step == ChartTimeStep{ChartTimeUnit::Hour, 1} && repeated.ticks.size() == 6 &&
            repeated.ticks[2] == utc(2026, 11, 1, 5) && repeated.ticks[3] == utc(2026, 11, 1, 6) &&
            strictly_increasing_inside(repeated, view_of(utc(2026, 11, 1, 3), 5 * kMicrosPerHour)),
        "a repeated hour keeps fixed spacing and strictly increasing ticks");
}

void gap_policy_on_day_ticks() {
    // Local midnight of 2026-11-04 is skipped (-03:00 until 03:00Z, then -02:00).
    const FakeStepProvider provider(utc(2026, 11, 4, 3), -10800, -7200);
    const TimeZone zone = TimeZone::provided(provider);
    const ChartTimeView view = view_of(utc(2026, 11, 2, 12), 96 * kMicrosPerHour);
    const auto later = chart_zoned_time_ticks(view, zone, 6);
    expect(later.step.unit == ChartTimeUnit::Day && later.adjusted == 1 && later.rejected == 0 &&
               strictly_increasing_inside(later, view),
           "the default policy moves the skipped midnight and reports it");
    bool has_later = false;
    for (const Instant t : later.ticks) {
        has_later = has_later || t == utc(2026, 11, 4, 3);
    }
    expect(has_later, "later: 01:00 local (03:00Z)");
    const auto earlier =
        chart_zoned_time_ticks(view, zone, 6, {CivilChoice::Earlier, CivilChoice::Earlier});
    bool has_earlier = false;
    for (const Instant t : earlier.ticks) {
        has_earlier = has_earlier || t == utc(2026, 11, 4, 2);
    }
    expect(has_earlier && earlier.adjusted == 1, "earlier: 23:00 local the day before (02:00Z)");
    const auto rejected =
        chart_zoned_time_ticks(view, zone, 6, {CivilChoice::Reject, CivilChoice::Earlier});
    expect(rejected.rejected == 1 && rejected.ticks.size() == later.ticks.size() - 1 &&
               strictly_increasing_inside(rejected, view),
           "reject drops the tick and counts it");
}

// 1 microsecond to 10,000 years and the full range, at several origins and zones.
void zoom_sweep() {
    std::vector<std::int64_t> spans = {1, 8, 10};
    for (std::int64_t s = 100; s < INT64_MAX / 10; s *= 10) {
        spans.push_back(s);
    }
    spans.push_back(315'569'520'000'000'000); // 10,000 years
    spans.push_back(INT64_MAX);
    const Instant origins[] = {
        Instant{},
        utc(2026, 12, 8, 3, 4, 5, 678'901),
        utc(5000, 6, 15),
        utc(-4000, 2, 29),
        utc(2026, 3, 8, 6, 59, 59, 999'999), // one microsecond before spring forward
        Instant::calendar_max(),
        Instant::calendar_min()};
    const FakeDstProvider dst_provider;
    const TimeZone zones[] = {TimeZone::utc(), *TimeZone::fixed_offset(5 * 3600 + 45 * 60),
                              *TimeZone::fixed_offset(-12600), TimeZone::provided(dst_provider)};
    constexpr std::int64_t kWidth = 1'000'003;
    int views = 0;
    bool all_ok = true;
    bool mapping_ok = true;
    bool count_ok = true;
    for (const std::int64_t span : spans) {
        for (const Instant origin : origins) {
            const ChartTimeView view = chart_time_clamp_view(origin, span);
            for (const TimeZone& zone : zones) {
                for (const int target : {2, 6, 12}) {
                    const auto ticks = chart_zoned_time_ticks(view, zone, target);
                    ++views;
                    all_ok = all_ok && strictly_increasing_inside(ticks, view);
                    count_ok =
                        count_ok && ticks.ticks.size() <= static_cast<std::size_t>(2 * target + 4);
                    for (const Instant t : ticks.ticks) {
                        // Exact integer mapping: pixel p holds t iff floor(offset * W / span) == p.
                        const auto px = view.pixel_floor(t, kWidth);
                        mapping_ok = mapping_ok && px && *px >= 0 && *px <= kWidth;
                        if (!px) {
                            continue;
                        }
                        const auto edge = view.instant_at_pixel(*px, kWidth);
                        mapping_ok = mapping_ok && edge && *edge <= t;
                        if (*px < kWidth) {
                            const auto next = view.instant_at_pixel(*px + 1, kWidth);
                            mapping_ok = mapping_ok && next && t <= *next;
                        }
#ifdef __SIZEOF_INT128__
                        const auto reference =
                            static_cast<std::int64_t>(static_cast<tessera::time_test::U128>(
                                                          t.micros() - view.origin.micros()) *
                                                      static_cast<std::uint64_t>(kWidth) /
                                                      static_cast<std::uint64_t>(view.span_us));
                        mapping_ok = mapping_ok && *px == reference;
#endif
                    }
                }
            }
        }
    }
    expect(views == static_cast<int>(spans.size()) * 7 * 4 * 3, "every combination ran");
    expect(all_ok, "ticks are non-empty, inside the view and strictly increasing at every zoom");
    expect(count_ok, "tick counts stay near the target at every zoom");
    expect(mapping_ok, "each tick maps to the exact integer pixel (128-bit reference where "
                       "available) between pixel edges");
}

void determinism_and_extremes() {
    const FakeDstProvider provider;
    const TimeZone zone = TimeZone::provided(provider);
    const ChartTimeView view = view_of(utc(2026, 3, 7), 5 * 86'400'000'000);
    const auto a = chart_zoned_time_ticks(view, zone, 6);
    const auto b = chart_zoned_time_ticks(view, zone, 6);
    expect(same_ticks(a.ticks, b.ticks) && a.step == b.step, "the same input gives the same ticks");

    // The narrowest view, one microsecond before a DST transition: still non-empty and ordered.
    const ChartTimeView edge = view_of(utc(2026, 3, 8, 6, 59, 59, 999'996), 8);
    const auto edge_ticks = chart_zoned_time_ticks(edge, zone, 6);
    expect(strictly_increasing_inside(edge_ticks, edge), "a view that straddles a transition");

    // Targets are clamped.
    expect(!chart_zoned_time_ticks(view, TimeZone::utc(), -5).ticks.empty() &&
               !chart_zoned_time_ticks(view, TimeZone::utc(), 100000).ticks.empty(),
           "out-of-range targets are clamped");
}

} // namespace

int main() {
    step_choice();
    utc_placement();
    fixed_offset_placement();
    dst_placement();
    gap_policy_on_day_ticks();
    zoom_sweep();
    determinism_and_extremes();
    return tessera::time_test::finish("chart_time_axis");
}
