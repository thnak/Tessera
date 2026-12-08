// SPDX-License-Identifier: MIT
//
// ChartTimeView: origin-relative integer mapping, exact pixel arithmetic, span clamping and repair
// of bad domains (docs/design/chart-time-model.md section 3).

#include "tessera/ui/chart/chart_time_view.hpp"
#include "time_test_support.hpp"

#include <cmath>
#include <cstdint>
#include <limits>

namespace {

using namespace tessera::ui::chart;
using tessera::time::Instant;
using tessera::time_test::expect;
using tessera::time_test::utc;

bool valid(const ChartTimeView& v) {
    return v.span_us >= kChartTimeMinSpanUs && v.origin >= Instant::calendar_min() &&
           v.end() <= Instant::calendar_max();
}

void mul_div_exact() {
    bool small_ok = true;
    for (std::uint64_t a = 0; a <= 120; ++a) {
        for (std::uint64_t w = 0; w <= 120; ++w) {
            for (std::uint64_t d = 1; d <= 40; ++d) {
                small_ok = small_ok && chart_time_mul_div_floor(a, w, d) == a * w / d;
            }
        }
    }
    expect(small_ok, "mul_div_floor matches the direct product for small values");
    expect(chart_time_mul_div_floor(INT64_MAX, 1, INT64_MAX) == 1 &&
               chart_time_mul_div_floor(INT64_MAX, 1000, INT64_MAX) == 1000 &&
               chart_time_mul_div_floor(INT64_MAX - 1, 1000, INT64_MAX) == 999,
           "the full-range edge");
    expect(chart_time_mul_div_floor(UINT64_C(1) << 62, 4, UINT64_C(1) << 62) == 4,
           "a product above 2^64 does not overflow");
#ifdef __SIZEOF_INT128__
    bool wide_ok = true;
    std::uint64_t state = 12345;
    for (int i = 0; i < 20000; ++i) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        const std::uint64_t d = (state >> 1) | 1U; // up to 2^63
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        const std::uint64_t a = state % (d + 1); // a <= d
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        const std::uint64_t w = state >> 33; // below 2^31
        const auto expected =
            static_cast<std::uint64_t>(static_cast<tessera::time_test::U128>(a) * w / d);
        wide_ok = wide_ok && chart_time_mul_div_floor(a, w, d) == expected;
    }
    expect(wide_ok, "mul_div_floor equals the 128-bit reference over 20000 random cases");
#endif
}

void mapping() {
    const ChartTimeView day{utc(2026, 12, 8), 86'400'000'000};
    expect(day.to_unit(utc(2026, 12, 8, 12)) == 0.5 && day.to_unit(utc(2026, 12, 8)) == 0.0 &&
               day.to_unit(day.end()) == 1.0 && day.to_unit(utc(2026, 12, 7)) == -1.0,
           "unit ratio");
    expect(day.to_pixel(utc(2026, 12, 8, 6), 800.0) == 200.0, "pixel");
    expect(day.pixel_floor(utc(2026, 12, 8, 12), 1000) == 500 &&
               day.pixel_floor(utc(2026, 12, 8), 1000) == 0 &&
               day.pixel_floor(day.end(), 1000) == 1000,
           "exact pixels at the ends and the middle");
    expect(!day.pixel_floor(utc(2026, 12, 7), 1000) &&
               !day.pixel_floor(utc(2026, 12, 9, 0, 0, 1), 1000) &&
               !day.pixel_floor(utc(2026, 12, 8), -1),
           "outside the view or a negative width has no pixel");
    expect(day.instant_at_pixel(250, 1000) == utc(2026, 12, 8, 6) &&
               day.instant_at_pixel(0, 1000) == day.origin &&
               day.instant_at_pixel(1000, 1000) == day.end() && !day.instant_at_pixel(1001, 1000) &&
               !day.instant_at_pixel(0, 0),
           "instant at a pixel");
    expect(day.contains(day.origin) && day.contains(day.end()) &&
               !day.contains(utc(2026, 12, 9, 0, 0, 1)),
           "contains is inclusive");

    // Far from the epoch: year 5000 is about 3e18 microseconds, above 2^53, where a double epoch
    // would round to multiples of 512. The origin-relative ratio stays exact.
    const ChartTimeView far{Instant::from_micros(utc(5000, 1, 1).micros() + 1), 8};
    expect(far.to_unit(Instant::from_micros(far.origin.micros() + 3)) == 0.375 &&
               far.pixel_floor(Instant::from_micros(far.origin.micros() + 3), 8) == 3 &&
               far.pixel_floor(Instant::from_micros(far.origin.micros() + 7), 1000) == 875,
           "microsecond positions are exact at year 5000");
    expect(day.to_unit(Instant::max()) > 1e7 && day.to_unit(Instant::min()) < -1e7,
           "an instant far outside saturates instead of overflowing");

    // Exact reference for every pixel of a wide view, using only int64 products that cannot
    // overflow.
    const ChartTimeView narrow{utc(2026, 12, 8), 1'000'003};
    bool ok = true;
    for (std::int64_t px = 0; px < 997; ++px) {
        const auto t = narrow.instant_at_pixel(px, 997);
        // The instant is floored, so it may sit a microsecond before the pixel edge; the next
        // microsecond is always inside pixel px.
        ok = ok && t && t->micros() - narrow.origin.micros() == px * 1'000'003 / 997 &&
             narrow.pixel_floor(Instant::from_micros(t->micros() + 1), 997) == px &&
             narrow.pixel_floor(*t, 997) <= px;
    }
    expect(ok, "instant_at_pixel and pixel_floor are exact and consistent");
}

void clamping() {
    expect(chart_time_clamp_view(Instant{}, 0).span_us == kChartTimeMinSpanUs &&
               chart_time_clamp_view(Instant{}, -5).span_us == kChartTimeMinSpanUs,
           "the minimum span is 8 microseconds");
    const ChartTimeView widest = chart_time_clamp_view(Instant{}, INT64_MAX);
    expect(widest.span_us == INT64_MAX && valid(widest), "the maximum span is the int64 range");
    const ChartTimeView high = chart_time_clamp_view(Instant::max(), 1'000'000);
    expect(valid(high) && high.end() == Instant::calendar_max(),
           "an origin beyond the range moves in");
    const ChartTimeView low = chart_time_clamp_view(Instant::min(), 1'000'000);
    expect(valid(low) && low.origin == Instant::calendar_min(), "and from below");
    const ChartTimeView inside = chart_time_clamp_view(utc(2026, 1, 1), 1'000'000);
    expect(inside.origin == utc(2026, 1, 1) && inside.span_us == 1'000'000,
           "a valid view is unchanged");

    const ChartTimeView panned = inside.panned(INT64_MAX);
    expect(valid(panned) && panned.end() == Instant::calendar_max() && panned.span_us == 1'000'000,
           "pan clamps at the end of the calendar");
    expect(inside.panned(-5'000'000).origin ==
               Instant::from_micros(utc(2026, 1, 1).micros() - 5'000'000),
           "a small pan is exact");
    expect(valid(inside.panned(INT64_MIN)), "pan clamps at the start");

    const ChartTimeView zoomed =
        ChartTimeView{utc(2026, 12, 8), 1'000'000'000'000}.with_span(1'000'000, 500, 1000);
    expect(valid(zoomed) && zoomed.span_us == 1'000'000, "zoom sets the span");
    const auto anchor =
        zoomed.pixel_floor(utc(2026, 12, 8).plus_micros(500'000'000'000).value(), 1000);
    expect(anchor && *anchor >= 499 && *anchor <= 500, "the instant under the cursor stays put");
    expect(ChartTimeView{utc(2026, 12, 8), 1000}.with_span(1, 0, 100).span_us ==
               kChartTimeMinSpanUs,
           "zoom in stops at the minimum span");
    expect(valid(ChartTimeView{utc(2026, 12, 8), 1000}.with_span(INT64_MAX, 50, 100)),
           "zoom out stops at the maximum span");
    expect(ChartTimeView{utc(2026, 12, 8), 1000}.with_span(2000, 5, 0).span_us == 2000,
           "no usable anchor still zooms");
}

void repair() {
    const auto ok = chart_time_view_from_bounds(utc(2026, 12, 1), utc(2026, 12, 8));
    expect(!ok.diagnostic && ok.view.origin == utc(2026, 12, 1) &&
               ok.view.end() == utc(2026, 12, 8),
           "a valid domain passes unchanged");

    const auto empty = chart_time_view_from_bounds(utc(2026, 12, 1), utc(2026, 12, 1));
    expect(empty.diagnostic && empty.diagnostic->code == kChartTimeSpan &&
               empty.view.span_us == kChartTimeMinSpanUs && empty.view.contains(utc(2026, 12, 1)) &&
               valid(empty.view),
           "an empty domain becomes the minimum span around the point");

    const auto inverted = chart_time_view_from_bounds(utc(2026, 12, 8), utc(2026, 12, 1));
    expect(inverted.diagnostic && inverted.diagnostic->code == kChartTimeSpan &&
               inverted.view.origin == utc(2026, 12, 1) && inverted.view.end() == utc(2026, 12, 8),
           "an inverted domain is swapped");

    const auto narrow =
        chart_time_view_from_bounds(Instant::from_micros(100), Instant::from_micros(103));
    expect(narrow.diagnostic && narrow.view.span_us == 8 &&
               narrow.view.contains(Instant::from_micros(100)) &&
               narrow.view.contains(Instant::from_micros(103)),
           "a 3 microsecond domain widens to 8 and keeps both ends");

    const auto whole = chart_time_view_from_bounds(Instant::min(), Instant::max());
    expect(whole.diagnostic && whole.diagnostic->code == kChartTimeSpan &&
               whole.view.span_us == INT64_MAX && valid(whole.view),
           "the whole int64 line clamps to the maximum span");

    const auto beyond =
        chart_time_view_from_bounds(Instant::max().plus_micros(-10).value(), Instant::max());
    expect(beyond.diagnostic && valid(beyond.view), "a domain past the calendar range moves in");

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const auto half = chart_time_view_from_micros(nan, 5.0);
    expect(half.diagnostic && half.diagnostic->code == kChartTimeSpan &&
               half.view.origin == Instant::from_micros(5) &&
               half.view.span_us == kChartTimeDefaultSpanUs,
           "one finite bound anchors a default day view");
    const auto none = chart_time_view_from_micros(inf, -inf);
    expect(none.diagnostic && none.view.origin == Instant{} &&
               none.view.span_us == kChartTimeDefaultSpanUs,
           "no finite bound gives the epoch day");
    const auto good = chart_time_view_from_micros(0.0, 1e6);
    expect(!good.diagnostic && good.view.span_us == 1'000'000, "finite doubles pass");
    const auto huge = chart_time_view_from_micros(1e30, 2e30);
    expect(huge.diagnostic && valid(huge.view), "out-of-range doubles clamp to a valid view");
    const auto huge_pair = chart_time_view_from_micros(-1e30, 1e30);
    expect(huge_pair.diagnostic && huge_pair.view.span_us == INT64_MAX && valid(huge_pair.view),
           "an enormous finite domain becomes the widest view");
    const auto swapped = chart_time_view_from_micros(10.0, 2.0);
    expect(swapped.diagnostic && swapped.view.origin == Instant::from_micros(2) &&
               swapped.view.span_us == 8,
           "doubles: inverted and narrow");
}

} // namespace

int main() {
    mul_div_exact();
    mapping();
    clamping();
    repair();
    return tessera::time_test::finish("chart_time_view");
}
