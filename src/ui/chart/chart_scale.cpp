// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_scale.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace tessera::ui::chart {

namespace {

constexpr int kMaxTicks = 1000; // guards a huge span with a tiny step

// Round x to 1, 2, 5 or 10 times a power of ten (Heckbert). `round` picks the nearest, otherwise
// the next one up, so a span is always covered.
double nice_number(double x, bool round) noexcept {
    const double exponent = std::floor(std::log10(x));
    const double fraction = x / std::pow(10.0, exponent);
    double nice = 10.0;
    if (round) {
        nice = fraction < 1.5 ? 1.0 : fraction < 3.0 ? 2.0 : fraction < 7.0 ? 5.0 : 10.0;
    } else {
        nice = fraction <= 1.0 ? 1.0 : fraction <= 2.0 ? 2.0 : fraction <= 5.0 ? 5.0 : 10.0;
    }
    return nice * std::pow(10.0, exponent);
}

// Howard Hinnant's civil-date algorithms (proleptic Gregorian, UTC).
std::int64_t days_from_civil(std::int64_t y, int m, int d) noexcept {
    y -= m <= 2 ? 1 : 0;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const std::int64_t yoe = y - era * 400;
    const std::int64_t mp = (m + 9) % 12;
    const std::int64_t doy = (153 * mp + 2) / 5 + d - 1;
    const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void civil_from_days(std::int64_t z, std::int64_t& y, int& m) noexcept {
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const std::int64_t doe = z - era * 146097;
    const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const std::int64_t mp = (5 * doy + 2) / 153;
    m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    y = yoe + era * 400 + (m <= 2 ? 1 : 0);
}

std::int64_t floor_div(std::int64_t a, std::int64_t b) noexcept {
    const std::int64_t q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

std::int64_t month_start(std::int64_t month_index) noexcept {
    const std::int64_t year = floor_div(month_index, 12);
    const int month = static_cast<int>(month_index - year * 12) + 1;
    return days_from_civil(year, month, 1) * 86400;
}

constexpr std::array<std::int64_t, 19> kFixedSteps{1,     2,     5,     10,    15,    30,   60,
                                                   120,   300,   600,   900,   1800,  3600, 7200,
                                                   10800, 21600, 43200, 86400, 604800};
constexpr std::array<int, 9> kMonthSteps{1, 3, 6, 12, 24, 60, 120, 240, 600};
constexpr double kSecondsPerMonth = 2629746.0; // mean Gregorian month

} // namespace

ChartNiceScale chart_nice_scale(double lo, double hi, int target_ticks,
                                bool include_zero) noexcept {
    ChartNiceScale out;
    if (!std::isfinite(lo) || !std::isfinite(hi)) {
        out.count = 5;
        return out;
    }
    if (lo > hi) {
        std::swap(lo, hi);
    }
    if (include_zero) {
        lo = std::min(lo, 0.0);
        hi = std::max(hi, 0.0);
    }
    if (lo == hi) {
        const double pad = lo == 0.0 ? 1.0 : std::abs(lo) * 0.1;
        lo -= pad;
        hi += pad;
    }
    target_ticks = std::max(target_ticks, 2);
    const double range = nice_number(hi - lo, false);
    out.step = nice_number(range / static_cast<double>(target_ticks - 1), true);
    // The 1e-9 slack keeps a data end that sits on a tick from growing a whole extra step.
    out.first_index = static_cast<std::int64_t>(std::floor(lo / out.step + 1e-9));
    const auto last = static_cast<std::int64_t>(std::ceil(hi / out.step - 1e-9));
    out.count = static_cast<int>(std::min<std::int64_t>(last - out.first_index + 1, kMaxTicks));
    out.min = static_cast<double>(out.first_index) * out.step;
    out.max = static_cast<double>(out.first_index + out.count - 1) * out.step;
    return out;
}

std::vector<double> chart_nice_ticks(const ChartNiceScale& scale) {
    std::vector<double> ticks;
    ticks.reserve(static_cast<std::size_t>(std::max(scale.count, 0)));
    for (int i = 0; i < scale.count; ++i) {
        ticks.push_back(scale.tick(i));
    }
    return ticks;
}

ChartTimeTicks chart_time_ticks(std::int64_t from, std::int64_t to, int target_ticks) {
    ChartTimeTicks out;
    if (to < from) {
        std::swap(from, to);
    }
    target_ticks = std::max(target_ticks, 2);
    const std::int64_t span = to - from;
    if (span == 0) {
        out.ticks.push_back(from);
        return out;
    }
    for (const std::int64_t step : kFixedSteps) {
        if (span <= step * (target_ticks - 1)) {
            out.step_seconds = step;
            for (std::int64_t t = floor_div(from + step - 1, step) * step; t <= to; t += step) {
                out.ticks.push_back(t);
            }
            return out;
        }
    }
    const double months = static_cast<double>(span) / kSecondsPerMonth;
    int step = kMonthSteps.back();
    for (const int candidate : kMonthSteps) {
        if (months <= static_cast<double>(candidate) * static_cast<double>(target_ticks - 1)) {
            step = candidate;
            break;
        }
    }
    out.step_months = step;
    std::int64_t year = 0;
    int month = 0;
    civil_from_days(floor_div(from, 86400), year, month);
    std::int64_t index = year * 12 + (month - 1);
    index =
        floor_div(index + step - 1, step) * step; // first aligned month at or after from's month
    while (month_start(index) < from) {
        index += step;
    }
    for (; month_start(index) <= to && out.ticks.size() < static_cast<std::size_t>(kMaxTicks);
         index += step) {
        out.ticks.push_back(month_start(index));
    }
    return out;
}

} // namespace tessera::ui::chart
