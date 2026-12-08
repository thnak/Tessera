// SPDX-License-Identifier: MIT
//
// PolarChartRaster animation (docs/design/chart-polar.md): the initial grow of every polar type at
// fixed instants, final-frame equality with the never-animated chart, the update tween, hover
// emphasis, reduced motion and idle zero-wake. Explicit time everywhere, no wall clock; the
// rasterizer records shapes so scenes are compared exactly.

#include "chart_polar_raster_support.hpp"

namespace {

using namespace tessera::test::chart_polar_raster;

void grow_instants() {
    for (const ChartType type : kAll) {
        RecordingRasterizer rec;
        RecordingRasterizer rec_static;
        PolarChartRaster raster(rec, config(sample(type)));
        PolarChartRaster still(rec_static, config(sample(type, false)));
        expect(!raster.animating(), "nothing runs before the first update");
        const std::vector<float> f0 = frame(raster, rec);
        expect(raster.animating(), "the first update starts the grow");
        (void)raster.advance(250.0);
        const std::vector<float> f25 = frame(raster, rec);
        (void)raster.advance(250.0);
        const std::vector<float> f50 = frame(raster, rec);
        (void)raster.advance(1000.0);
        const std::vector<float> fend = frame(raster, rec);
        const std::vector<float> fstatic = frame(still, rec_static);
        expect(f0 != f25 && f25 != f50 && f50 != fend, "the instants differ from one another");
        expect(fend == fstatic,
               "the finished frame equals the never-animated chart, shape for shape");
        expect(!raster.animating(), "the grow ends");
        expect(!still.animating(), "an animations-off chart never runs");
        const rp::RasterTarget unused{};
        (void)unused;
    }
}

void grow_values() {
    RecordingRasterizer rec;
    PolarChartRaster r(rec, config(sample(ChartType::RadialBar)));
    (void)r.update();
    const PolarLayout& l = r.layout();
    expect(near(r.tween().records()[0].end_angle, r.tween().records()[0].start_angle),
           "a ring starts with no sweep");
    (void)r.advance(500.0);
    expect(near(r.tween().records()[0].end_angle - r.tween().records()[0].start_angle,
                0.5 * (l.marks[0].a1 - l.marks[0].a0), 1e-4),
           "linear easing: half the sweep at half the time");
    (void)r.advance(500.0);
    expect(near(r.tween().records()[0].end_angle, l.marks[0].a1, 1e-6), "the end state is exact");

    RecordingRasterizer rec2;
    PolarChartRaster f(rec2, config(sample(ChartType::Funnel)));
    (void)f.update();
    expect(near(f.tween().records()[1].rect.width, 0.0), "a segment starts with no width");
    (void)f.advance(500.0);
    const ChartTweenRecord& mid = f.tween().records()[1];
    expect(near(mid.rect.width, 0.5 * f.layout().marks[1].rect.width, 1e-3) &&
               near(mid.rect.x + 0.5 * mid.rect.width, f.layout().center.x, 1e-3),
           "a segment unfolds symmetrically about its centre line");

    ChartSpec staggered = sample(ChartType::PolarArea);
    staggered.options.animations.gradually = true;
    staggered.options.animations.gradually_delay_ms = 100.0;
    RecordingRasterizer rec3;
    PolarChartRaster st(rec3, config(staggered));
    (void)st.update();
    (void)st.advance(300.0);
    expect(st.tween().records()[0].radius > st.tween().records()[3].radius,
           "gradually staggers the items: later wedges are behind");
}

void update_tween() {
    for (const ChartType type : kAll) {
        RecordingRasterizer rec;
        PolarChartRaster r(rec, config(sample(type)));
        (void)r.update();
        (void)r.advance(5000.0);
        (void)frame(r, rec);
        ChartSpec next = sample(type);
        if (type == ChartType::Gauge) {
            next.series[0].data = {30.0};
        } else {
            for (ChartSeriesSpec& s : next.series) {
                s.data[0] += 9.0;
                s.data[1] *= 0.5;
            }
        }
        const std::vector<float> before = frame(r, rec);
        expect(r.set_spec(next), "a valid spec of the same type is accepted");
        expect(frame(r, rec) != before || r.animating(), "the new data is drawn");
        expect(r.animating(), "a data change starts the update tween");
        (void)r.advance(250.0);
        const std::vector<float> mid = frame(r, rec);
        (void)r.advance(1000.0);
        const std::vector<float> end = frame(r, rec);
        RecordingRasterizer rs;
        ChartSpec still = next;
        still.options.animations = chart_animations_off();
        PolarChartRaster fresh(rs, config(still));
        expect(mid != before && mid != end, "the middle differs from both ends");
        expect(end == frame(fresh, rs), "the tween ends on the new chart exactly");
    }
    RecordingRasterizer rec;
    ChartSpec snap = sample(ChartType::PolarArea);
    PolarChartRaster r(rec, config(snap));
    (void)r.update();
    (void)r.advance(5000.0);
    snap.options.animations.dynamic = false;
    snap.series[0].data[0] = 5.0;
    expect(r.set_spec(snap) && (void(r.update()), !r.animating()), "dynamic: false snaps");
}

void hover_emphasis() {
    for (const ChartType type : kAll) {
        RecordingRasterizer rec;
        PolarChartRaster r(rec, config(sample(type)));
        (void)r.update();
        (void)r.advance(5000.0);
        const std::vector<float> rest = frame(r, rec);
        const PolarMark& target =
            r.layout().marks[type == ChartType::Radar ? 2 : (type == ChartType::Gauge ? 0 : 1)];
        expect(!r.set_hover_point({-50.0f, -50.0f}) && !r.hovered().has_value(),
               "a miss does nothing");
        expect(r.set_hover_point(target.anchor), "hovering a mark reports a change");
        expect(r.hovered().has_value() && r.layout().marks[*r.hovered()].index == target.index,
               "the hovered mark is the one under the pointer");
        expect(!r.set_hover_point(target.anchor), "the same mark again is no change");
        expect(r.animating(), "emphasis runs as a tween");
        (void)r.advance(1000.0);
        const std::vector<float> held = frame(r, rec);
        expect(held != rest, "a held hover is drawn though the tween is idle");
        expect(!r.animating() && r.tween().has_emphasis(), "idle but emphasised");
        expect(r.clear_hover(), "leaving clears");
        (void)r.advance(1000.0);
        expect(frame(r, rec) == rest, "leaving restores the static frame bit for bit");
    }
    ChartSpec off = sample(ChartType::RadialBar, false);
    RecordingRasterizer rec;
    PolarChartRaster r(rec, config(off));
    (void)r.update();
    const std::vector<float> rest = frame(r, rec);
    expect(r.set_hover_point(r.layout().marks[1].anchor), "hover works with animations off");
    expect(!r.animating() && frame(r, rec) != rest, "and applies instantly");
}

void reduced_motion() {
    RecordingRasterizer rec;
    PolarChartRaster r(rec, config(sample(ChartType::Gauge)));
    r.set_reduced_motion(true);
    const std::vector<float> f = frame(r, rec);
    RecordingRasterizer rs;
    PolarChartRaster still(rs, config(sample(ChartType::Gauge, false)));
    expect(!r.animating() && f == frame(still, rs), "reduced motion shows the end state at once");

    RecordingRasterizer rec2;
    PolarChartRaster mid(rec2, config(sample(ChartType::Radar)));
    (void)mid.update();
    (void)mid.advance(300.0);
    expect(mid.animating(), "mid flight");
    mid.set_reduced_motion(true);
    expect(!mid.animating(), "a mid-flight flip finishes the tween");
    RecordingRasterizer rs2;
    PolarChartRaster still2(rs2, config(sample(ChartType::Radar, false)));
    expect(frame(mid, rec2) == frame(still2, rs2), "and draws the end state");

    ChartSpec spec = sample(ChartType::Funnel);
    spec.options.animations.reduced_motion = true;
    RecordingRasterizer rec3;
    PolarChartRaster viaspec(rec3, config(spec));
    (void)viaspec.update();
    expect(!viaspec.animating(), "the record's reduced_motion wins too");
}

void idle() {
    RecordingRasterizer rec;
    PolarChartRaster r(rec, config(sample(ChartType::PolarArea)));
    (void)r.update();
    (void)r.advance(5000.0);
    (void)r.update();
    const int calls = rec.calls;
    expect(!r.advance(16.0) && !r.animating(), "an idle chart does not advance");
    const ChartRasterUpdate u = r.update();
    expect(!u.changed && rec.calls == calls, "an idle chart redraws nothing");
    expect(!r.advance(0.0) && !r.advance(-5.0), "a non-positive step does nothing");
    r.invalidate();
    expect(r.update().changed && rec.calls == calls + 1, "invalidate forces one redraw");
    ChartSpec off = sample(ChartType::Gauge, false);
    RecordingRasterizer rec2;
    PolarChartRaster s(rec2, config(off));
    (void)s.update();
    expect(!s.animating() && !s.advance(10.0), "a static chart schedules nothing");
}

} // namespace

int main() {
    grow_instants();
    grow_values();
    update_tween();
    hover_emphasis();
    reduced_motion();
    idle();
    return finish("chart_polar_anim");
}
