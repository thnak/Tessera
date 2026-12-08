// SPDX-License-Identifier: MIT

#include "tessera/time/civil.hpp"
#include "tessera/ui/chart/chart_time_axis.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace tessera::ui::chart {

using tessera::time::CivilKind;
using tessera::time::CivilPolicy;
using tessera::time::floor_div;
using tessera::time::floor_mod;
using tessera::time::Instant;
using tessera::time::kMicrosPerDay;
using tessera::time::kMicrosPerHour;
using tessera::time::kMicrosPerMinute;
using tessera::time::kMicrosPerSecond;
using tessera::time::LocalDateTime;
using tessera::time::TimeZone;

namespace {

constexpr std::size_t kMaxTicks = 1024;
constexpr int kMaxSplitDepth = 80;

constexpr std::array<ChartTimeStep, 58> kSteps = {{
    {ChartTimeUnit::Microsecond, 1},   {ChartTimeUnit::Microsecond, 2},
    {ChartTimeUnit::Microsecond, 5},   {ChartTimeUnit::Microsecond, 10},
    {ChartTimeUnit::Microsecond, 20},  {ChartTimeUnit::Microsecond, 50},
    {ChartTimeUnit::Microsecond, 100}, {ChartTimeUnit::Microsecond, 200},
    {ChartTimeUnit::Microsecond, 500}, {ChartTimeUnit::Millisecond, 1},
    {ChartTimeUnit::Millisecond, 2},   {ChartTimeUnit::Millisecond, 5},
    {ChartTimeUnit::Millisecond, 10},  {ChartTimeUnit::Millisecond, 20},
    {ChartTimeUnit::Millisecond, 50},  {ChartTimeUnit::Millisecond, 100},
    {ChartTimeUnit::Millisecond, 200}, {ChartTimeUnit::Millisecond, 500},
    {ChartTimeUnit::Second, 1},        {ChartTimeUnit::Second, 2},
    {ChartTimeUnit::Second, 5},        {ChartTimeUnit::Second, 10},
    {ChartTimeUnit::Second, 15},       {ChartTimeUnit::Second, 30},
    {ChartTimeUnit::Minute, 1},        {ChartTimeUnit::Minute, 2},
    {ChartTimeUnit::Minute, 5},        {ChartTimeUnit::Minute, 10},
    {ChartTimeUnit::Minute, 15},       {ChartTimeUnit::Minute, 30},
    {ChartTimeUnit::Hour, 1},          {ChartTimeUnit::Hour, 2},
    {ChartTimeUnit::Hour, 3},          {ChartTimeUnit::Hour, 6},
    {ChartTimeUnit::Hour, 12},         {ChartTimeUnit::Day, 1},
    {ChartTimeUnit::Day, 2},           {ChartTimeUnit::Week, 1},
    {ChartTimeUnit::Month, 1},         {ChartTimeUnit::Month, 2},
    {ChartTimeUnit::Quarter, 1},       {ChartTimeUnit::Quarter, 2},
    {ChartTimeUnit::Year, 1},          {ChartTimeUnit::Year, 2},
    {ChartTimeUnit::Year, 5},          {ChartTimeUnit::Decade, 1},
    {ChartTimeUnit::Decade, 2},        {ChartTimeUnit::Decade, 5},
    {ChartTimeUnit::Decade, 10},       {ChartTimeUnit::Decade, 20},
    {ChartTimeUnit::Decade, 50},       {ChartTimeUnit::Decade, 100},
    {ChartTimeUnit::Decade, 200},      {ChartTimeUnit::Decade, 500},
    {ChartTimeUnit::Decade, 1000},     {ChartTimeUnit::Decade, 2000},
    {ChartTimeUnit::Decade, 5000},     {ChartTimeUnit::Decade, 10000},
}};

// Nominal length of one unit in microseconds (a month and a year are the mean Gregorian ones).
double unit_us(ChartTimeUnit unit) {
    switch (unit) {
    case ChartTimeUnit::Microsecond:
        return 1.0;
    case ChartTimeUnit::Millisecond:
        return 1e3;
    case ChartTimeUnit::Second:
        return 1e6;
    case ChartTimeUnit::Minute:
        return 6e7;
    case ChartTimeUnit::Hour:
        return 3.6e9;
    case ChartTimeUnit::Day:
        return 8.64e10;
    case ChartTimeUnit::Week:
        return 6.048e11;
    case ChartTimeUnit::Month:
        return 2'629'746e6;
    case ChartTimeUnit::Quarter:
        return 3 * 2'629'746e6;
    case ChartTimeUnit::Year:
        return 31'556'952e6;
    case ChartTimeUnit::Decade:
        return 10 * 31'556'952e6;
    }
    return 1.0;
}

double nominal_us(const ChartTimeStep& step) {
    return unit_us(step.unit) * static_cast<double>(step.count);
}

bool is_sub_day(ChartTimeUnit unit) {
    return unit < ChartTimeUnit::Day;
}

// Exact length in microseconds of a sub-day step.
std::int64_t fixed_step_us(const ChartTimeStep& step) {
    switch (step.unit) {
    case ChartTimeUnit::Microsecond:
        return step.count;
    case ChartTimeUnit::Millisecond:
        return step.count * 1000;
    case ChartTimeUnit::Second:
        return step.count * kMicrosPerSecond;
    case ChartTimeUnit::Minute:
        return step.count * kMicrosPerMinute;
    default:
        return step.count * kMicrosPerHour;
    }
}

// The offset at an instant in microseconds; a provider error reads as 0 (UTC).
std::int64_t offset_us(const TimeZone& zone, std::int64_t at) {
    const auto seconds = zone.offset_seconds_at(Instant::from_micros(at));
    return seconds ? std::int64_t{*seconds} * kMicrosPerSecond : 0;
}

struct Segment {
    std::int64_t from;
    std::int64_t to;
    std::int64_t offset;
};

// Splits [a, b] into runs with one constant offset by bisecting where the ends (or the middle)
// disagree. Assumes few transitions in the window, which holds for sub-day steps.
void split_segments(const TimeZone& zone, std::int64_t a, std::int64_t b, int depth,
                    std::vector<Segment>& out) {
    const std::int64_t offset_a = offset_us(zone, a);
    const std::int64_t offset_b = offset_us(zone, b);
    const std::int64_t width = b - a;
    if (depth >= kMaxSplitDepth || width < 1 || (offset_a == offset_b && width < 2)) {
        out.push_back({a, b, offset_a});
        return;
    }
    if (offset_a != offset_b && width == 1) {
        out.push_back({a, a, offset_a});
        out.push_back({b, b, offset_b});
        return;
    }
    const std::int64_t mid = a + width / 2;
    if (offset_a == offset_b && offset_us(zone, mid) == offset_a) {
        out.push_back({a, b, offset_a});
        return;
    }
    split_segments(zone, a, mid, depth + 1, out);
    split_segments(zone, mid + 1, b, depth + 1, out);
}

// Ticks at wall-clock multiples of step_us inside one constant-offset run.
void segment_ticks(const Segment& segment, std::int64_t step_us, std::vector<Instant>& out) {
    const std::int64_t first = -floor_div(-(segment.from + segment.offset), step_us);
    const std::int64_t last = floor_div(segment.to + segment.offset, step_us);
    for (std::int64_t k = first; k <= last && out.size() < kMaxTicks; ++k) {
        out.push_back(Instant::from_micros(k * step_us - segment.offset));
    }
}

ChartZonedTimeTicks sub_day_ticks(const ChartTimeView& view, const TimeZone& zone,
                                  const ChartTimeStep& step) {
    ChartZonedTimeTicks out;
    out.step = step;
    const std::int64_t from = view.origin.micros();
    const std::int64_t to = view.end().micros();
    std::vector<Segment> segments;
    if (zone.has_constant_offset()) {
        segments.push_back({from, to, offset_us(zone, from)});
    } else {
        split_segments(zone, from, to, 0, segments);
    }
    for (const Segment& segment : segments) {
        segment_ticks(segment, fixed_step_us(step), out.ticks);
    }
    return out;
}

// The smallest and largest offset seen over the view, sampled at 17 points.
void offset_range(const ChartTimeView& view, const TimeZone& zone, std::int64_t& lo,
                  std::int64_t& hi) {
    const std::int64_t from = view.origin.micros();
    lo = hi = offset_us(zone, from);
    if (zone.has_constant_offset()) {
        return;
    }
    const std::int64_t stride = view.span_us / 16;
    for (int i = 1; i <= 16; ++i) {
        const std::int64_t at = i == 16 ? view.end().micros() : from + stride * i;
        const std::int64_t value = offset_us(zone, at);
        lo = std::min(lo, value);
        hi = std::max(hi, value);
    }
}

// Civil dates (days since the epoch) whose local midnight is a tick for the step, in [lo, hi].
std::vector<std::int64_t> civil_days(const ChartTimeStep& step, std::int64_t lo, std::int64_t hi) {
    std::vector<std::int64_t> days;
    std::int64_t stride = 0;
    std::int64_t first = 0;
    switch (step.unit) {
    case ChartTimeUnit::Day:
        stride = step.count;
        first = -floor_div(-lo, stride) * stride;
        break;
    case ChartTimeUnit::Week:
        // 1970-01-01 is a Thursday, so Mondays are the days with (day + 3) divisible by 7.
        stride = 7;
        first = lo + floor_mod(-(lo + 3), 7);
        break;
    default: {
        std::int64_t months = step.count;
        if (step.unit == ChartTimeUnit::Quarter) {
            months *= 3;
        } else if (step.unit == ChartTimeUnit::Year) {
            months *= 12;
        } else if (step.unit == ChartTimeUnit::Decade) {
            months *= 120;
        }
        const auto start = tessera::time::civil_from_days(lo);
        if (!start) {
            return days;
        }
        const std::int64_t index = std::int64_t{start->year} * 12 + (start->month - 1);
        for (std::int64_t m = -floor_div(-index, months) * months; days.size() < kMaxTicks;
             m += months) {
            const std::int64_t year = floor_div(m, 12);
            if (year > tessera::time::kMaxYear) {
                break;
            }
            const std::int64_t day =
                tessera::time::days_from_civil(year, static_cast<int>(floor_mod(m, 12)) + 1, 1);
            if (day > hi) {
                break;
            }
            if (day >= lo) {
                days.push_back(day);
            }
        }
        return days;
    }
    }
    for (std::int64_t d = first; d <= hi && days.size() < kMaxTicks; d += stride) {
        days.push_back(d);
    }
    return days;
}

ChartZonedTimeTicks civil_ticks(const ChartTimeView& view, const TimeZone& zone,
                                const ChartTimeStep& step, CivilPolicy policy) {
    ChartZonedTimeTicks out;
    out.step = step;
    const std::int64_t from = view.origin.micros();
    const std::int64_t to = view.end().micros();
    std::int64_t min_offset = 0;
    std::int64_t max_offset = 0;
    offset_range(view, zone, min_offset, max_offset);
    const std::int64_t lo_day = floor_div(from + min_offset, kMicrosPerDay) - 1;
    const std::int64_t hi_day = floor_div(to + max_offset, kMicrosPerDay) + 1;
    for (const std::int64_t day : civil_days(step, lo_day, hi_day)) {
        const auto local = LocalDateTime::from_local_micros(day * kMicrosPerDay);
        if (!local) {
            continue;
        }
        const auto resolved = zone.to_instant(*local, policy);
        if (!resolved) {
            ++out.rejected;
            continue;
        }
        const Instant t = resolved->instant;
        if (t.micros() < from || t.micros() > to || (!out.ticks.empty() && t <= out.ticks.back())) {
            continue;
        }
        if (resolved->kind != CivilKind::Unique) {
            ++out.adjusted;
        }
        out.ticks.push_back(t);
    }
    return out;
}

} // namespace

std::string_view chart_time_unit_name(ChartTimeUnit unit) noexcept {
    switch (unit) {
    case ChartTimeUnit::Microsecond:
        return "microsecond";
    case ChartTimeUnit::Millisecond:
        return "millisecond";
    case ChartTimeUnit::Second:
        return "second";
    case ChartTimeUnit::Minute:
        return "minute";
    case ChartTimeUnit::Hour:
        return "hour";
    case ChartTimeUnit::Day:
        return "day";
    case ChartTimeUnit::Week:
        return "week";
    case ChartTimeUnit::Month:
        return "month";
    case ChartTimeUnit::Quarter:
        return "quarter";
    case ChartTimeUnit::Year:
        return "year";
    case ChartTimeUnit::Decade:
        return "decade";
    }
    return "unknown";
}

int chart_time_target_ticks(double width_px, double min_label_px) noexcept {
    if (!(width_px > 0.0) || !(min_label_px > 0.0)) {
        return 2;
    }
    const double count = std::floor(width_px / min_label_px);
    return static_cast<int>(std::clamp(count, 2.0, 100.0));
}

ChartZonedTimeTicks chart_zoned_time_ticks(const ChartTimeView& view, const TimeZone& zone,
                                           int target_ticks, CivilPolicy policy) {
    target_ticks = std::clamp(target_ticks, 2, 100);
    const double span = static_cast<double>(view.span_us);
    std::size_t index = kSteps.size() - 1;
    for (std::size_t i = 0; i < kSteps.size(); ++i) {
        if (nominal_us(kSteps[i]) * static_cast<double>(target_ticks - 1) >= span) {
            index = i;
            break;
        }
    }
    // A step wider than the view can miss every tick: fall back to finer steps until one lands.
    for (;; --index) {
        const ChartTimeStep& step = kSteps[index];
        ChartZonedTimeTicks out = is_sub_day(step.unit) ? sub_day_ticks(view, zone, step)
                                                        : civil_ticks(view, zone, step, policy);
        if (!out.ticks.empty()) {
            return out;
        }
        if (index == 0) {
            out.ticks.push_back(view.origin);
            return out;
        }
    }
}

} // namespace tessera::ui::chart
