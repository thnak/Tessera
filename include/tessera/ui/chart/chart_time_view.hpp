// SPDX-License-Identifier: MIT
//
// ChartTimeView: the visible time range of a chart axis as {origin Instant, span_us int64}
// (docs/design/chart-time-model.md section 3). Mapping is origin-relative and integer: a position
// is (t - origin) as int64, converted to double only as the ratio to span_us; the pixel and instant
// helpers are exact integer arithmetic (floor of offset * width / span, no rounding error at any
// zoom). Views are kept inside Instant::calendar_min()..calendar_max() with a span between
// kChartTimeMinSpanUs and INT64_MAX, so a view always has a calendar form.

#pragma once

#include "tessera/time/instant.hpp"
#include "tessera/ui/chart/chart_time_diagnostics.hpp"

#include <cstdint>
#include <optional>

namespace tessera::ui::chart {

// 8 ticks of the finest unit (one microsecond): a pixel never maps to less than one microsecond.
inline constexpr std::int64_t kChartTimeMinSpanUs = 8;
inline constexpr std::int64_t kChartTimeMaxSpanUs = INT64_MAX;
// The view a non-finite domain is repaired to: one day from the epoch.
inline constexpr std::int64_t kChartTimeDefaultSpanUs = 86'400'000'000;

// floor(a * w / d) without overflow in the product. Needs 0 < d <= 2^63 and a result that fits
// uint64 (the callers keep a * w / d at most max(a, w)). Exact for every input.
[[nodiscard]] std::uint64_t chart_time_mul_div_floor(std::uint64_t a, std::uint64_t w,
                                                     std::uint64_t d) noexcept;

struct ChartTimeView {
    tessera::time::Instant origin;
    std::int64_t span_us = kChartTimeDefaultSpanUs;

    // origin + span_us, saturating at Instant::max().
    [[nodiscard]] tessera::time::Instant end() const noexcept;
    [[nodiscard]] bool contains(tessera::time::Instant t) const noexcept;

    // t - origin in microseconds, saturating at the int64 limits for an instant far outside.
    [[nodiscard]] std::int64_t offset_us(tessera::time::Instant t) const noexcept;
    // offset_us / span_us: 0 at the origin, 1 at the end, outside [0, 1] when t is outside the
    // view.
    [[nodiscard]] double to_unit(tessera::time::Instant t) const noexcept;
    [[nodiscard]] double to_pixel(tessera::time::Instant t, double width_px) const noexcept;
    // floor(offset * width / span) as an exact integer; nullopt when t is outside the view or
    // width_px is negative.
    [[nodiscard]] std::optional<std::int64_t> pixel_floor(tessera::time::Instant t,
                                                          std::int64_t width_px) const noexcept;
    // origin + floor(span * px / width); nullopt unless 0 <= px <= width and width > 0.
    [[nodiscard]] std::optional<tessera::time::Instant>
    instant_at_pixel(std::int64_t px, std::int64_t width_px) const noexcept;

    // The view with a new span (clamped to the limits) that keeps the instant under anchor_px fixed
    // to within one pixel of rounding (the anchor offset is floored in both views).
    [[nodiscard]] ChartTimeView with_span(std::int64_t new_span_us, std::int64_t anchor_px,
                                          std::int64_t width_px) const noexcept;
    // The view shifted by delta_us, clamped so it stays inside the calendar range.
    [[nodiscard]] ChartTimeView panned(std::int64_t delta_us) const noexcept;
};

// The nearest valid view to {origin, span_us}: span clamped to the limits, origin moved so the
// whole view lies inside the calendar range.
[[nodiscard]] ChartTimeView chart_time_clamp_view(tessera::time::Instant origin,
                                                  std::int64_t span_us) noexcept;

struct ChartTimeViewRepair {
    ChartTimeView view;
    std::optional<ChartTimeDiagnostic> diagnostic; // TESSERA_CHART_TIME_SPAN when anything changed
};

// A requested domain [from, to] replaced by the nearest valid view: swapped when inverted, widened
// to the minimum span (centred) when empty or narrower, clamped to the limits. Valid input passes
// through unchanged with no diagnostic.
[[nodiscard]] ChartTimeViewRepair chart_time_view_from_bounds(tessera::time::Instant from,
                                                              tessera::time::Instant to);

// The same for a domain given as epoch microseconds in double (an options object): non-finite
// values are repaired (a finite one becomes the origin of a default one-day view; none finite gives
// the epoch day), out-of-range values are clamped to the calendar range.
[[nodiscard]] ChartTimeViewRepair chart_time_view_from_micros(double from_us, double to_us);

} // namespace tessera::ui::chart
