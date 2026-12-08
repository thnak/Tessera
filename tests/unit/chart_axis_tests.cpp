// SPDX-License-Identifier: MIT
// The composed chart's value axis (docs/design/chart-axes-composition.md): linear and logarithmic
// scales, reversed direction, ticks, forced bounds, the monochrome ramp and the rescale tween.
// Pure units: no rasterizer, explicit dt, no wall clock.

#include "chart_anim_support.hpp"
#include "tessera/ui/chart/chart_axis.hpp"
#include "tessera/ui/chart/chart_axis_tween.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {

using namespace tessera::ui::chart;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::linear_animations;
using tessera::test::chart_anim::near;

bool ascending(const std::vector<double>& v) {
    return std::ranges::is_sorted(v) && std::ranges::adjacent_find(v) == v.end();
}

void linear_axis() {
    const ChartAxis a = make_chart_axis(0.0, 97.0, {});
    expect(a.min == 0.0 && a.max == 100.0, "a linear axis rounds out to a nice scale");
    expect(!a.ticks.empty() && ascending(a.ticks) && a.ticks.front() == 0.0 &&
               a.ticks.back() == 100.0,
           "ticks ascend from the minimum to the maximum");
    expect(a.fraction(0.0) == 0.0 && a.fraction(100.0) == 1.0 && a.fraction(25.0) == 0.25,
           "fraction runs 0..1 over the domain");
    expect(near(a.value_at(0.25), 25.0, 1e-9), "value_at inverts fraction");
    expect(a.fraction(-50.0) == 0.0 && a.fraction(500.0) == 1.0, "a value outside clamps");
    expect(a.plottable(-3.0) && !a.plottable(std::nan("")),
           "a linear axis places any finite value");
    expect(a.baseline() == 0.0, "bars start at zero");

    ChartAxisInput rev;
    rev.reversed = true;
    const ChartAxis r = make_chart_axis(0.0, 97.0, rev);
    expect(r.fraction(0.0) == 1.0 && r.fraction(100.0) == 0.0 && r.fraction(25.0) == 0.75,
           "a reversed axis flips the fraction");
    expect(near(r.value_at(0.75), 25.0, 1e-9), "value_at inverts a reversed axis");

    ChartAxisInput forced;
    forced.min = 10.0;
    forced.max = 50.0;
    const ChartAxis f = make_chart_axis(0.0, 97.0, forced);
    expect(f.min == 10.0 && f.max == 50.0 && !f.ticks.empty() && f.ticks.front() >= 10.0 &&
               f.ticks.back() <= 50.0,
           "forced bounds win and the ticks stay inside them");
    ChartAxisInput inverted;
    inverted.min = 50.0;
    inverted.max = 10.0;
    expect(make_chart_axis(0.0, 97.0, inverted).max == 100.0,
           "an inverted pair falls back to the scale");

    const ChartAxis none = make_chart_axis(std::numeric_limits<double>::infinity(),
                                           -std::numeric_limits<double>::infinity(), {});
    expect(none.min == 0.0 && none.max == 1.0, "no data gives the unit axis");
    ChartAxisInput zero;
    zero.include_zero = true;
    expect(make_chart_axis(40.0, 90.0, zero).min == 0.0, "include_zero grows the axis to zero");
}

void log_axis() {
    ChartAxisInput in;
    in.scale = ChartAxisScale::Log;
    const ChartAxis a = make_chart_axis(3.0, 870.0, in);
    expect(a.scale == ChartAxisScale::Log && a.min == 1.0 && a.max == 1000.0,
           "a log axis rounds out to whole powers of ten");
    expect(a.ticks == std::vector<double>({1.0, 10.0, 100.0, 1000.0}),
           "three decades tick at the powers");
    expect(a.fraction(1.0) == 0.0 && a.fraction(1000.0) == 1.0, "the ends are 0 and 1");
    expect(near(a.fraction(10.0), 1.0 / 3.0, 1e-5) && near(a.fraction(100.0), 2.0 / 3.0, 1e-5),
           "equal ratios are equal distances");
    expect(near(a.value_at(0.5), 31.6228, 1e-3), "value_at is geometric");
    expect(a.fraction(0.0) == 0.0 && a.fraction(-4.0) == 0.0,
           "a non-positive value reads as the minimum");
    expect(!a.plottable(0.0) && !a.plottable(-1.0) && a.plottable(0.5),
           "a log axis cannot place zero");
    expect(a.baseline() == 1.0, "bars start at the minimum");
    expect(near(a.value_at(a.fraction(10.0)), 10.0, 1e-3),
           "value_at inverts fraction on a log axis");

    const ChartAxis few = make_chart_axis(2.0, 80.0, in);
    expect(few.ticks == std::vector<double>({1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0}),
           "two decades add the 2 and 5 multiples");

    const ChartAxis many = make_chart_axis(1.0, 1e9, in);
    expect(many.ticks.size() <= 6 && ascending(many.ticks) && many.ticks.front() == 1.0,
           "many decades thin out to at most the tick amount");

    const ChartAxis small = make_chart_axis(0.002, 0.7, in);
    expect(small.min == 0.001 && small.max == 1.0, "fractional decades round out");

    ChartAxisInput two = in;
    two.log_base = 2.0;
    const ChartAxis b2 = make_chart_axis(3.0, 20.0, two);
    expect(b2.min == 2.0 && b2.max == 32.0 &&
               b2.ticks == std::vector<double>({2.0, 4.0, 8.0, 16.0, 32.0}),
           "base 2 ticks at the powers of two");

    ChartAxisInput forced = in;
    forced.min = 5.0;
    forced.max = 500.0;
    const ChartAxis f = make_chart_axis(1.0, 1000.0, forced);
    expect(f.min == 5.0 && f.max == 500.0 &&
               f.ticks == std::vector<double>({5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0}),
           "forced log bounds keep round ticks inside them");
    ChartAxisInput bad = in;
    bad.min = -3.0;
    expect(make_chart_axis(3.0, 870.0, bad).min == 1.0, "a non-positive forced bound is ignored");

    const ChartAxis none = make_chart_axis(std::numeric_limits<double>::infinity(),
                                           -std::numeric_limits<double>::infinity(), in);
    expect(none.min == 1.0 && none.max == 10.0, "no data gives [1, base]");
    ChartAxisInput rev = in;
    rev.reversed = true;
    const ChartAxis r = make_chart_axis(3.0, 870.0, rev);
    expect(r.fraction(1.0) == 1.0 && r.fraction(1000.0) == 0.0, "a reversed log axis flips");
    expect(chart_log_ticks(10.0, 10.0, 10.0, 6).empty() &&
               !chart_log_ticks(3.0, 7.0, 10.0, 6).empty(),
           "ticks need min < max and fall back to something inside a narrow range");
    expect(make_chart_axis(3.0, 870.0, in).ticks == a.ticks &&
               make_chart_axis(3.0, 870.0, in).min == a.min,
           "the same input gives the same axis");
}

void monochrome() {
    ChartMonochromeOptions m;
    m.color = tessera::rendering::path::Rgba8{40, 100, 200, 255};
    m.steps = 5;
    m.intensity = 0.8f;
    const auto ramp = chart_monochrome_ramp(m, {0, 0, 0, 255});
    expect(ramp.size() == 5 && ramp.front().r == 40 && ramp.front().g == 100 &&
               ramp.front().b == 200,
           "the first shade is the base colour");
    expect(ramp.back().r == 212 && ramp.back().g == 224 && ramp.back().b == 244,
           "the last shade is mixed towards white by the intensity");
    bool lighter = true;
    for (std::size_t i = 1; i < ramp.size(); ++i) {
        lighter = lighter && ramp[i].r >= ramp[i - 1].r && ramp[i].b >= ramp[i - 1].b;
    }
    expect(lighter, "each shade is lighter than the one before");
    m.shade_to_light = false;
    const auto dark = chart_monochrome_ramp(m, {0, 0, 0, 255});
    expect(dark.back().r == 8 && dark.back().b == 40, "shade_to_light off mixes towards black");
    ChartMonochromeOptions unset;
    expect(chart_monochrome_ramp(unset, {9, 8, 7, 255}).front().r == 9,
           "an unset colour uses the fallback");
    m.steps = 1000;
    expect(chart_monochrome_ramp(m, {0, 0, 0, 255}).size() ==
               static_cast<std::size_t>(kMaxMonochromeSteps),
           "the step count is clamped");
}

ChartAxis axis_with(double lo, double hi) {
    ChartAxisInput in;
    in.min = lo;
    in.max = hi;
    return make_chart_axis(lo, hi, in);
}

void tween_axes() {
    const std::vector<ChartAxis> from{axis_with(0.0, 100.0)};
    const std::vector<ChartAxis> to{axis_with(0.0, 200.0)};
    ChartAxisTween tween;
    expect(!tween.active() && !tween.advance(100.0), "an idle tween does no work");
    tween.begin(from, to, linear_animations());
    expect(tween.active() && near(tween.current()[0].max, 100.0, 1e-9),
           "it starts at the old domain");
    expect(tween.advance(250.0) && near(tween.current()[0].max, 150.0, 1e-6) &&
               tween.current()[0].min == 0.0,
           "a linear tween is halfway at half the time");
    expect(near(tween.remaining_ms(), 250.0, 1e-9), "the time left is reported");
    expect(tween.current()[0].ticks == to[0].ticks, "the ticks are the target's");
    expect(!tween.advance(-5.0) && !tween.advance(std::nan("")), "a bad dt does nothing");
    expect(tween.advance(300.0) && !tween.active() && tween.current()[0].max == 200.0 &&
               tween.current()[0].min == 0.0,
           "the end is exactly the target");

    ChartAnimationOptions off = linear_animations();
    off.enabled = false;
    tween.begin(from, to, off);
    expect(!tween.active() && tween.current()[0].max == 200.0, "animations off snap");
    ChartAnimationOptions reduced = linear_animations();
    reduced.reduced_motion = true;
    tween.begin(from, to, reduced);
    expect(!tween.active() && tween.current()[0].max == 200.0, "reduced motion snaps");
    ChartAnimationOptions fixed = linear_animations();
    fixed.dynamic = false;
    tween.begin(from, to, fixed);
    expect(!tween.active(), "dynamic false snaps");
    tween.begin(from, from, linear_animations());
    expect(!tween.active(), "an unchanged domain runs nothing");
    tween.begin({}, to, linear_animations());
    expect(!tween.active() && tween.current().size() == 1, "a different axis count snaps");

    ChartAxisInput log;
    log.scale = ChartAxisScale::Log;
    const std::vector<ChartAxis> lfrom{make_chart_axis(1.0, 100.0, log)};
    const std::vector<ChartAxis> lto{make_chart_axis(1.0, 10000.0, log)};
    tween.begin(lfrom, lto, linear_animations());
    expect(tween.advance(250.0) && near(tween.current()[0].max, 1000.0, 1e-6),
           "a log axis rescales geometrically (half way from 10^2 to 10^4 is 10^3)");
    tween.begin(from, lfrom, linear_animations());
    expect(!tween.active(), "axes of different kinds snap");
    ChartAxisInput rev;
    rev.reversed = true;
    rev.min = 0.0;
    rev.max = 100.0;
    tween.begin(from, std::vector<ChartAxis>{make_chart_axis(0.0, 100.0, rev)},
                linear_animations());
    expect(!tween.active(), "a flipped direction snaps");

    ChartAnimationOptions eased = linear_animations();
    eased.easing = {tessera::ui::animation::EasingKind::CubicBezier, 0.42f, 0.0f, 0.58f, 1.0f};
    tween.begin(from, to, eased);
    (void)tween.advance(125.0);
    const double quarter = tween.current()[0].max;
    expect(quarter > 100.0 && quarter < 125.0, "ease-in-out starts slower than linear");
}

} // namespace

int main() {
    linear_axis();
    log_axis();
    monochrome();
    tween_axes();
    return tessera::test::chart_anim::finish("chart_axis");
}
