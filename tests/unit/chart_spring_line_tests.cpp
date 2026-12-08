// SPDX-License-Identifier: MIT
// Spring easing and the animated line and area of the options chart (parity doc section 3): the
// spring step response, the spring on a ChartTween (overshoot, exact end), the initial left to
// right reveal at fixed instants, the point tween of a data update (matched, entering, leaving),
// reduced motion and the idle chart. Explicit dt, no wall clock.

#include "chart_anim_support.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_tween.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

using namespace tessera::test::chart_anim;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kW = 200;
constexpr std::uint32_t kH = 108;

chart::ChartSpec line_spec(chart::ChartType type = chart::ChartType::Line) {
    chart::ChartSpec spec;
    spec.type = type;
    spec.series = {{"A", {10, 30, 20, 40}, {}}, {"B", {5, 15, 25, 10}, {}}};
    spec.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    spec.options.animations = linear_animations();
    return spec;
}

chart::OptionsChartConfig config_for(const chart::ChartSpec& spec) {
    chart::OptionsChartConfig c;
    c.width = kW;
    c.height = kH;
    c.spec = spec;
    return c;
}

std::vector<float> static_fingerprint(chart::ChartSpec spec) {
    spec.options.animations = chart::chart_animations_off();
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(spec));
    (void)raster.update();
    return fingerprint(rec.drawn);
}

// The largest x of the stroke shapes (the drawn line), or -1 when there is none.
float stroke_extent(const std::vector<path::PathShape>& shapes) {
    float x = -1.0f;
    for (const path::PathShape& s : shapes) {
        if (!s.paint.stroke) {
            continue;
        }
        for (const path::PathSegment& g : s.path.segments) {
            x = std::max({x, g.p0.x, g.kind == path::SegmentKind::cubic_to ? g.p2.x : g.p0.x});
        }
    }
    return x;
}

void spring_unit() {
    expect(chart::chart_spring_ease(0.0f, 0.55f) == 0.0f &&
               chart::chart_spring_ease(-1.0f, 0.55f) == 0.0f,
           "the spring starts at 0");
    expect(chart::chart_spring_ease(1.0f, 0.55f) == 1.0f &&
               chart::chart_spring_ease(3.0f, 0.2f) == 1.0f,
           "and ends at exactly 1");
    float peak = 0.0f;
    for (int i = 1; i < 100; ++i) {
        peak = std::max(peak, chart::chart_spring_ease(static_cast<float>(i) / 100.0f, 0.4f));
    }
    expect(peak > 1.1f, "a light damping overshoots the target");
    float critical = 0.0f;
    float last = 0.0f;
    bool monotone = true;
    for (int i = 1; i <= 100; ++i) {
        const float v = chart::chart_spring_ease(static_cast<float>(i) / 100.0f, 1.0f);
        monotone = monotone && v >= last - 1e-6f;
        critical = std::max(critical, v);
        last = v;
    }
    expect(monotone && critical <= 1.0f + 1e-6f, "critical damping rises without overshoot");
    expect(chart::chart_spring_ease(0.5f, 7.0f) == chart::chart_spring_ease(0.5f, 1.0f),
           "a damping ratio above 1 clamps to critical");
    expect(chart::chart_spring_ease(0.5f, std::nanf("")) == chart::chart_spring_ease(0.5f, 0.55f),
           "a non-finite ratio falls back to the default");
    expect(chart::chart_spring_ease(0.37f, 0.5f) == chart::chart_spring_ease(0.37f, 0.5f),
           "the response is deterministic");
}

void spring_on_the_tween() {
    chart::ChartAnimationOptions a = linear_animations();
    a.spring = true;
    a.spring_damping = 0.4f;
    chart::ChartTween tween(a);
    chart::ChartTweenRecord r;
    r.key = 1;
    r.rect = {10.0f, 50.0f, 20.0f, 40.0f};
    tween.start(std::span<const chart::ChartTweenRecord>(&r, 1), chart::ChartInitialDraw::Grow,
                {chart::ChartGrowAxis::Vertical, 90.0f});
    float tallest = 0.0f;
    bool never_negative = true;
    for (int i = 0; i < 100; ++i) {
        (void)tween.advance(10.0);
        tallest = std::max(tallest, tween.records()[0].rect.height);
        never_negative = never_negative && tween.records()[0].rect.height >= 0.0f;
    }
    expect(tallest > 44.0f, "the spring grows the bar past its height before it settles");
    expect(!tween.is_active() && tween.records()[0].rect.height == 40.0f &&
               tween.records()[0].rect.y == 50.0f,
           "the finished spring is exactly the final record");
    expect(never_negative, "sizes never go negative");

    chart::ChartTween bezier(linear_animations());
    bezier.start(std::span<const chart::ChartTweenRecord>(&r, 1), chart::ChartInitialDraw::Grow,
                 {chart::ChartGrowAxis::Vertical, 90.0f});
    float plain = 0.0f;
    for (int i = 0; i < 100; ++i) {
        (void)bezier.advance(10.0);
        plain = std::max(plain, bezier.records()[0].rect.height);
    }
    expect(plain == 40.0f, "without the spring the bar never passes its height");

    chart::ChartSpec spec = line_spec();
    spec.options.animations.spring = true;
    spec.options.animations.spring_damping = 3.0f;
    bool bad = false;
    for (const chart::ChartDiagnostic& d : chart::validate_chart_options(spec)) {
        bad = bad || (d.code == "TESSERA_CHART_ANIMATION" &&
                      d.path == "options.animations.spring_damping");
    }
    expect(bad, "a damping ratio over 1 is a validation error");
}

void line_reveal() {
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(line_spec()));
    rec.clear();
    expect(raster.update().changed && raster.animating(), "the first update starts the draw");
    expect(stroke_extent(rec.drawn) < 0.0f, "at t = 0 no line is drawn yet");
    const auto& pts = raster.scene().line_points[0];
    const float x0 = pts.front().x;
    const float x1 = pts.back().x;
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update();
    expect(near(stroke_extent(rec.drawn), x0 + 0.5f * (x1 - x0), 0.01),
           "at half the time the line reaches half its span");
    (void)raster.advance(250.0);
    rec.clear();
    (void)raster.update();
    expect(near(stroke_extent(rec.drawn), x0 + 0.75f * (x1 - x0), 0.01),
           "and three quarters at 75 percent");
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update();
    expect(!raster.animating() && fingerprint(rec.drawn) == static_fingerprint(line_spec()),
           "the finished reveal is bit-identical to the static chart");
    expect(!raster.advance(100.0) && !raster.update().changed, "an idle line chart does nothing");

    RecordingRasterizer area_rec;
    chart::OptionsChartRaster area(area_rec, config_for(line_spec(chart::ChartType::Area)));
    (void)area.update();
    (void)area.advance(300.0);
    area_rec.clear();
    (void)area.update();
    float fill_x = -1.0f;
    for (const path::PathShape& s : area_rec.drawn) {
        if (s.paint.fill && s.paint.fill->a == 89) { // the area fill: 35 percent of 255
            for (const path::PathSegment& g : s.path.segments) {
                fill_x = std::max(fill_x, g.p0.x);
            }
        }
    }
    expect(fill_x > 0.0f && fill_x < raster.scene().line_points[0].back().x - 20.0f,
           "an area chart reveals its fill with the line");
    (void)area.advance(5000.0);
    area_rec.clear();
    (void)area.update();
    expect(fingerprint(area_rec.drawn) == static_fingerprint(line_spec(chart::ChartType::Area)),
           "the finished area equals the static area");
}

void line_update_tween() {
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(line_spec()));
    (void)raster.update();
    (void)raster.advance(5000.0);
    (void)raster.update();
    const float old_y = raster.scene().line_points[0][1].y;

    chart::ChartSpec next = line_spec();
    next.series[0].data[1] = 20.0f; // the scale stays the same: 40 is still the maximum
    expect(raster.set_spec(next), "a new spec");
    (void)raster.update();
    const float new_y = raster.scene().line_points[0][1].y;
    expect(new_y > old_y + 1.0f, "the point moved down");
    auto record_y = [&](std::size_t series, std::size_t index) {
        for (const chart::ChartTweenRecord& r : raster.tween().records()) {
            if (r.key == chart::options_chart_key(series, index)) {
                return r.y;
            }
        }
        return -1.0f;
    };
    expect(near(record_y(0, 1), old_y, 1e-3),
           "at the start of the update the point is where it was");
    (void)raster.advance(250.0);
    expect(near(record_y(0, 1), 0.5f * (old_y + new_y), 1e-2), "halfway it is half way");
    rec.clear();
    (void)raster.update();
    expect(fingerprint(rec.drawn) != static_fingerprint(next),
           "the mid frame is not the end frame");
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update();
    expect(!raster.animating() && fingerprint(rec.drawn) == static_fingerprint(next),
           "the finished update equals the static chart of the new spec");

    // A longer series: the new point enters from the baseline.
    chart::ChartSpec longer = next;
    longer.series[0].data.push_back(35.0f);
    longer.series[1].data.push_back(12.0f);
    longer.options.xaxis.categories.push_back("Q5");
    expect(raster.set_spec(longer), "a longer spec");
    (void)raster.update();
    bool entering = false;
    for (const chart::ChartTweenRecord& r : raster.tween().records()) {
        entering = entering || (r.key == chart::options_chart_key(0, 4) &&
                                r.life == chart::ChartTweenRecord::Life::Entering);
    }
    expect(entering, "the added point is an entering record");
    (void)raster.advance(5000.0);
    rec.clear();
    (void)raster.update();
    expect(fingerprint(rec.drawn) == static_fingerprint(longer),
           "and settles into the longer chart");

    // A shorter series: the removed point leaves and is gone at the end.
    expect(raster.set_spec(next), "back to four points");
    (void)raster.update();
    (void)raster.advance(100.0);
    bool leaving = false;
    for (const chart::ChartTweenRecord& r : raster.tween().records()) {
        leaving = leaving || (r.key == chart::options_chart_key(0, 4) &&
                              r.life == chart::ChartTweenRecord::Life::Leaving);
    }
    expect(leaving, "the removed point is a leaving record while the tween runs");
    (void)raster.advance(5000.0);
    rec.clear();
    (void)raster.update();
    expect(fingerprint(rec.drawn) == static_fingerprint(next), "and is gone at the end");
}

void line_reduced_motion() {
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(line_spec()));
    raster.set_reduced_motion(true);
    (void)raster.update();
    expect(!raster.animating() && fingerprint(rec.drawn) == static_fingerprint(line_spec()),
           "reduced motion draws the finished line at once");
    chart::ChartSpec next = line_spec();
    next.series[0].data[2] = 33.0f;
    expect(raster.set_spec(next), "an update under reduced motion");
    rec.clear();
    (void)raster.update();
    expect(!raster.animating() && fingerprint(rec.drawn) == static_fingerprint(next),
           "snaps to the new data");

    chart::ChartSpec off = line_spec();
    off.options.animations = chart::chart_animations_off();
    RecordingRasterizer rec2;
    chart::OptionsChartRaster plain(rec2, config_for(off));
    (void)plain.update();
    expect(!plain.animating() && !plain.advance(100.0), "animations off animate nothing");
}

} // namespace

int main() {
    spring_unit();
    spring_on_the_tween();
    line_reveal();
    line_update_tween();
    line_reduced_motion();
    return finish("chart_spring_line");
}
