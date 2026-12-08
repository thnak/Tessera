// SPDX-License-Identifier: MIT
// Pie and donut animation (parity doc section 3): the sweep at fixed instants, the final frame
// equal to a never-animated pie, the value-update tween, `dynamic: false`, reduced motion, the idle
// pie, and hover emphasis (a short tween, held while hovered, back to the static scene on leave).
// Explicit dt, no wall clock; pixels are in tests/gpu/chart_anim_golden_tests.cpp.

#include "chart_anim_support.hpp"
#include "tessera/ui/chart/pie_chart.hpp"

#include <cstdint>
#include <vector>

namespace {

using namespace tessera::test::chart_anim;

constexpr float kPi = 3.14159265358979f;
constexpr float kStart = -1.57079632679489661923f;

chart::PieChartConfig pie_config(bool animated, float inner = 0.0f) {
    chart::PieChartConfig c;
    c.width = 100;
    c.height = 100;
    c.inner_ratio = inner;
    c.colors = {path::Rgba8{255, 0, 0, 255}, path::Rgba8{0, 255, 0, 255},
                path::Rgba8{0, 0, 255, 255}};
    if (animated) {
        c.animations = linear_animations();
    }
    return c;
}

// What a pie of `values` draws with animation off.
std::vector<float> static_fingerprint(const std::vector<float>& values, float inner = 0.0f) {
    RecordingRasterizer rec;
    chart::PieChartRaster raster(rec, pie_config(false, inner));
    (void)raster.update(values);
    return fingerprint(rec.drawn);
}

const std::vector<float> kValues{30.0f, 20.0f, 50.0f};

void sweep_sectors_at_instants() {
    RecordingRasterizer rec;
    chart::PieChartRaster raster(rec, pie_config(true));
    expect(raster.update(kValues).changed && raster.animating(),
           "the first update starts the sweep");
    expect(rec.calls == 0, "at t=0 every sector has zero sweep and nothing is drawn");

    expect(raster.advance(250.0), "advance reports a change");
    rec.clear();
    expect(raster.update(kValues).changed, "the sweep step redraws");
    auto records = raster.tween().records();
    expect(near(records[0].start_angle, kStart) &&
               near(records[0].end_angle, kStart + 0.5f * kPi) &&
               records[1].start_angle == records[1].end_angle &&
               records[2].start_angle == records[2].end_angle,
           "at 25 percent the first sector is cut at a quarter of the circle");
    expect(rec.drawn.size() == 1, "only the open sector is drawn");

    (void)raster.advance(250.0);
    rec.clear();
    (void)raster.update(kValues);
    records = raster.tween().records();
    expect(near(records[0].end_angle, kStart + 0.6f * kPi) &&
               near(records[1].end_angle, kStart + kPi) &&
               records[2].start_angle == records[2].end_angle && rec.drawn.size() == 2,
           "at 50 percent two sectors are complete and the third has not opened");

    (void)raster.advance(250.0);
    records = raster.tween().records();
    expect(near(records[2].start_angle, kStart + kPi) &&
               near(records[2].end_angle, kStart + 1.5f * kPi),
           "at 75 percent the third sector is half open");
}

void final_equals_static() {
    for (const float inner : {0.0f, 0.6f}) {
        RecordingRasterizer rec;
        chart::PieChartRaster raster(rec, pie_config(true, inner));
        (void)raster.update(kValues);
        (void)raster.advance(5000.0);
        rec.clear();
        expect(raster.update(kValues).changed && !raster.animating(),
               "the finishing frame is drawn and the pie goes idle");
        expect(fingerprint(rec.drawn) == static_fingerprint(kValues, inner),
               "the final frame equals the static pie, pie and donut");
    }
}

void update_tween() {
    RecordingRasterizer rec;
    chart::PieChartRaster raster(rec, pie_config(true));
    (void)raster.update(kValues);
    (void)raster.advance(5000.0);
    (void)raster.update(kValues);
    const std::vector<float> next{10.0f, 20.0f, 70.0f};
    expect(raster.update(next).changed && raster.animating(), "a new value set starts a tween");
    (void)raster.advance(250.0);
    const auto records = raster.tween().records();
    expect(near(records[0].end_angle, kStart + 0.4f * kPi),
           "halfway the first sector is midway between 30 and 10 percent");
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update(next);
    expect(!raster.animating() && fingerprint(rec.drawn) == static_fingerprint(next),
           "the tween ends on the static pie of the new values");

    chart::PieChartConfig off = pie_config(true);
    off.animations.dynamic = false;
    chart::PieChartRaster snap(rec, off);
    (void)snap.update(kValues);
    (void)snap.advance(5000.0);
    (void)snap.update(kValues);
    expect(snap.update(next).changed && !snap.animating(), "dynamic false snaps to the new values");
}

void reduced_motion() {
    RecordingRasterizer rec;
    chart::PieChartRaster raster(rec, pie_config(true));
    raster.set_reduced_motion(true);
    (void)raster.update(kValues);
    expect(!raster.animating() && fingerprint(rec.drawn) == static_fingerprint(kValues),
           "reduced motion draws the end state at the first update");

    chart::PieChartRaster mid(rec, pie_config(true));
    (void)mid.update(kValues);
    (void)mid.advance(300.0);
    expect(mid.animating(), "a second pie is mid-sweep");
    mid.set_reduced_motion(true);
    rec.clear();
    expect(!mid.animating() && mid.update(kValues).changed &&
               fingerprint(rec.drawn) == static_fingerprint(kValues),
           "flipping reduced motion mid-flight jumps to the end state");
}

void idle_pie_does_nothing() {
    RecordingRasterizer rec;
    chart::PieChartRaster still(rec, pie_config(false));
    expect(still.update(kValues).changed && !still.animating(), "a static pie draws once");
    const int calls = rec.calls;
    for (int i = 0; i < 20; ++i) {
        expect(!still.advance(16.0) && !still.update(kValues).changed && !still.animating(),
               "a static pie never advances, redraws or wants a frame");
    }
    expect(rec.calls == calls, "no rasterize call while idle");

    chart::PieChartRaster live(rec, pie_config(true));
    (void)live.update(kValues);
    (void)live.advance(5000.0);
    (void)live.update(kValues);
    expect(!live.advance(16.0) && !live.update(kValues).changed, "a finished sweep is idle");
}

path::Rgba8 fill_of(const std::vector<path::PathShape>& shapes, std::uint8_t r, std::uint8_t g) {
    for (const path::PathShape& s : shapes) {
        if (s.paint.fill.has_value() && s.paint.fill->r == r && s.paint.fill->g == g) {
            return *s.paint.fill;
        }
    }
    return {0, 0, 0, 0};
}

void hover_emphasis() {
    RecordingRasterizer rec;
    chart::PieChartRaster raster(rec, pie_config(true));
    expect(!raster.set_hover_point({71.0f, 29.0f}), "no hover before the first update");
    (void)raster.update(kValues);
    (void)raster.advance(5000.0);
    (void)raster.update(kValues);
    const path::PointF in_slice0{71.0f, 29.0f}; // up and right of the centre: the first slice
    expect(raster.set_hover_point(in_slice0) && raster.hovered_slice() == 0U,
           "a point in a slice hovers it");
    expect(!raster.set_hover_point(in_slice0), "the same slice again changes nothing");
    expect(raster.animating(), "the hover tween wants frames");
    (void)raster.advance(75.0);
    rec.clear();
    expect(raster.update(kValues).changed, "the hover step redraws");
    expect(near(raster.tween().records()[0].emphasis, 0.5) &&
               raster.tween().records()[1].emphasis == 0.0f,
           "halfway the hovered slice has half emphasis, the others none");
    expect(fill_of(rec.drawn, 255, 0).a == 255 && fill_of(rec.drawn, 0, 255).a == 204,
           "the other slices dim while the hovered one keeps its colour");
    (void)raster.advance(200.0);
    rec.clear();
    expect(!raster.animating() && raster.update(kValues).changed &&
               fill_of(rec.drawn, 0, 255).a == 153,
           "a held hover is drawn at full emphasis while the tween is idle");
    expect(!raster.update(kValues).changed && fingerprint(rec.drawn) != static_fingerprint(kValues),
           "and a held hover redraws nothing more");

    expect(raster.set_hover_point({1.0f, 1.0f}) && !raster.hovered_slice().has_value(),
           "a miss clears the hover");
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update(kValues);
    expect(!raster.animating() && !raster.tween().has_emphasis() &&
               fingerprint(rec.drawn) == static_fingerprint(kValues),
           "after the hover fades out the scene is the static pie again");
    expect(!raster.clear_hover(), "clearing an absent hover is a no-op");

    chart::PieChartRaster plain(rec, pie_config(false));
    (void)plain.update(kValues);
    expect(plain.set_hover_point(in_slice0) && !plain.animating(),
           "hover works with animation off and is instant");
    rec.clear();
    (void)plain.update(kValues);
    expect(plain.tween().records()[0].emphasis == 1.0f && fill_of(rec.drawn, 0, 255).a == 153,
           "an animation-off pie shows the full emphasis at once");
}

} // namespace

int main() {
    sweep_sectors_at_instants();
    final_equals_static();
    update_tween();
    reduced_motion();
    idle_pie_does_nothing();
    hover_emphasis();
    return finish("chart_pie_anim");
}
