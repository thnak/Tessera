// SPDX-License-Identifier: MIT

#include "tessera/time/civil.hpp"
#include "tessera/ui/chart/chart_time_view.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::chart {

using tessera::time::checked_add;
using tessera::time::checked_sub;
using tessera::time::Instant;

namespace {

ChartTimeDiagnostic span_diagnostic(std::string message) {
    return ChartTimeDiagnostic{kChartTimeSpan, {}, std::move(message)};
}

double clamp_to_calendar(double micros, bool& changed) {
    const double lo = static_cast<double>(Instant::calendar_min().micros());
    const double hi = static_cast<double>(Instant::calendar_max().micros());
    if (micros < lo || micros > hi) {
        changed = true;
        return micros < lo ? lo : hi;
    }
    return micros;
}

} // namespace

std::uint64_t chart_time_mul_div_floor(std::uint64_t a, std::uint64_t w, std::uint64_t d) noexcept {
    // a = k * d + b with b < d; floor(a * w / d) = k * w + floor(b * w / d). The second term is
    // built bit by bit over w (Horner), keeping the running quotient q and remainder r of
    // (prefix of w) * b divided by d; r stays below d <= 2^63 so doubling it cannot overflow.
    const std::uint64_t k = a / d;
    const std::uint64_t b = a % d;
    std::uint64_t q = 0;
    std::uint64_t r = 0;
    for (int bit = 63; bit >= 0; --bit) {
        q <<= 1;
        r <<= 1;
        if (r >= d) {
            r -= d;
            ++q;
        }
        if (((w >> bit) & 1U) != 0U) {
            r += b;
            if (r >= d) {
                r -= d;
                ++q;
            }
        }
    }
    return k * w + q;
}

Instant ChartTimeView::end() const noexcept {
    const auto sum = origin.plus_micros(span_us);
    return sum ? *sum : Instant::max();
}

bool ChartTimeView::contains(Instant t) const noexcept {
    return t >= origin && t <= end();
}

std::int64_t ChartTimeView::offset_us(Instant t) const noexcept {
    const auto diff = checked_sub(t.micros(), origin.micros());
    if (diff) {
        return *diff;
    }
    return t > origin ? INT64_MAX : INT64_MIN;
}

double ChartTimeView::to_unit(Instant t) const noexcept {
    return static_cast<double>(offset_us(t)) / static_cast<double>(span_us);
}

double ChartTimeView::to_pixel(Instant t, double width_px) const noexcept {
    return to_unit(t) * width_px;
}

std::optional<std::int64_t> ChartTimeView::pixel_floor(Instant t,
                                                       std::int64_t width_px) const noexcept {
    const auto diff = checked_sub(t.micros(), origin.micros());
    if (!diff || *diff < 0 || *diff > span_us || width_px < 0) {
        return std::nullopt;
    }
    return static_cast<std::int64_t>(chart_time_mul_div_floor(static_cast<std::uint64_t>(*diff),
                                                              static_cast<std::uint64_t>(width_px),
                                                              static_cast<std::uint64_t>(span_us)));
}

std::optional<Instant> ChartTimeView::instant_at_pixel(std::int64_t px,
                                                       std::int64_t width_px) const noexcept {
    if (width_px <= 0 || px < 0 || px > width_px) {
        return std::nullopt;
    }
    const auto offset = static_cast<std::int64_t>(chart_time_mul_div_floor(
        static_cast<std::uint64_t>(span_us), static_cast<std::uint64_t>(px),
        static_cast<std::uint64_t>(width_px)));
    return origin.plus_micros(offset);
}

ChartTimeView ChartTimeView::with_span(std::int64_t new_span_us, std::int64_t anchor_px,
                                       std::int64_t width_px) const noexcept {
    const std::int64_t span = std::clamp(new_span_us, kChartTimeMinSpanUs, kChartTimeMaxSpanUs);
    const auto anchor = instant_at_pixel(anchor_px, width_px);
    if (!anchor) {
        return chart_time_clamp_view(origin, span);
    }
    const auto shift = static_cast<std::int64_t>(chart_time_mul_div_floor(
        static_cast<std::uint64_t>(span), static_cast<std::uint64_t>(anchor_px),
        static_cast<std::uint64_t>(width_px)));
    const auto moved = checked_sub(anchor->micros(), shift);
    return chart_time_clamp_view(moved ? Instant::from_micros(*moved) : origin, span);
}

ChartTimeView ChartTimeView::panned(std::int64_t delta_us) const noexcept {
    const auto moved = checked_add(origin.micros(), delta_us);
    if (!moved) {
        return chart_time_clamp_view(delta_us > 0 ? Instant::max() : Instant::min(), span_us);
    }
    return chart_time_clamp_view(Instant::from_micros(*moved), span_us);
}

ChartTimeView chart_time_clamp_view(Instant origin, std::int64_t span_us) noexcept {
    ChartTimeView view;
    view.span_us = std::clamp(span_us, kChartTimeMinSpanUs, kChartTimeMaxSpanUs);
    // calendar_max is positive and span_us at most INT64_MAX, so the difference cannot overflow;
    // it stays above calendar_min, so the allowed origin range is never empty.
    const std::int64_t lo = Instant::calendar_min().micros();
    const std::int64_t hi = Instant::calendar_max().micros() - view.span_us;
    view.origin = Instant::from_micros(std::clamp(origin.micros(), lo, hi));
    return view;
}

ChartTimeViewRepair chart_time_view_from_bounds(Instant from, Instant to) {
    const bool inverted = to < from;
    if (inverted) {
        std::swap(from, to);
    }
    const auto measured = from.micros_until(to);
    std::int64_t span = measured ? *measured : kChartTimeMaxSpanUs;
    Instant origin = from;
    const bool narrow = span < kChartTimeMinSpanUs;
    if (narrow) {
        // Centre the widened view on the requested point.
        const auto shifted = origin.plus_micros(-((kChartTimeMinSpanUs - span) / 2));
        origin = shifted ? *shifted : origin;
        span = kChartTimeMinSpanUs;
    }
    ChartTimeViewRepair out;
    out.view = chart_time_clamp_view(origin, span);
    if (inverted) {
        out.diagnostic = span_diagnostic("time domain is inverted (min is after max); swapped");
    } else if (narrow) {
        out.diagnostic = span_diagnostic(
            "time domain is empty or narrower than 8 microseconds; widened to the minimum span");
    } else if (out.view.origin != origin || out.view.span_us != span) {
        out.diagnostic = span_diagnostic("time domain is outside the supported range; clamped");
    }
    return out;
}

ChartTimeViewRepair chart_time_view_from_micros(double from_us, double to_us) {
    const bool from_ok = std::isfinite(from_us);
    const bool to_ok = std::isfinite(to_us);
    if (!from_ok || !to_ok) {
        bool changed = false;
        Instant origin;
        if (from_ok || to_ok) {
            const double finite = std::floor(clamp_to_calendar(from_ok ? from_us : to_us, changed));
            origin = Instant::from_micros(static_cast<std::int64_t>(finite));
        }
        ChartTimeViewRepair out;
        out.view = chart_time_clamp_view(origin, kChartTimeDefaultSpanUs);
        out.diagnostic =
            span_diagnostic("time domain is not finite; replaced by a default one-day view");
        return out;
    }
    bool clamped = false;
    const double lo = std::floor(clamp_to_calendar(from_us, clamped));
    const double hi = std::floor(clamp_to_calendar(to_us, clamped));
    ChartTimeViewRepair out =
        chart_time_view_from_bounds(Instant::from_micros(static_cast<std::int64_t>(lo)),
                                    Instant::from_micros(static_cast<std::int64_t>(hi)));
    if (clamped && !out.diagnostic) {
        out.diagnostic = span_diagnostic("time domain is outside the supported range; clamped");
    }
    return out;
}

} // namespace tessera::ui::chart
