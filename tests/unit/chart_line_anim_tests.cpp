// SPDX-License-Identifier: MIT
// Line and area initial-draw animation (parity doc section 3): the left-to-right reveal at fixed
// instants, the area fade, the final frame equal to a never-animated chart, streaming samples that
// never tween, reduced motion, and the idle chart that wakes nothing. Pixels are not compared
// here beyond equality; the contact sheet is tests/gpu/chart_anim_golden_tests.cpp.

#include "chart_anim_support.hpp"
#include "chart_line_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/chart/chart_tween_bridge.hpp"
#include "tessera/ui/chart/line_chart.hpp"
#include "tessera/ui/dirty.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using namespace tessera::test::chart_anim;
namespace rhi = tessera::rendering::rhi;
using tessera::test::chart_line::ColumnRasterizer;
using tessera::test::chart_line::feed;

constexpr std::uint32_t kW = 100;

chart::LineChartConfig line_config(bool animated, bool area = false) {
    chart::LineChartConfig c;
    c.width = kW;
    c.height = 40;
    c.pixels_per_second = 10.0;
    c.value_min = 0.0f;
    c.value_max = 1.0f;
    if (animated) {
        c.animations = linear_animations();
    }
    if (area) {
        c.fill = path::Rgba8{90, 190, 250, 64};
    }
    return c;
}

// A window exactly full of data: 100 samples 0.1 s apart at 10 px/s fill the 100 columns.
struct Fixture {
    chart::ChartSeriesRing ring{400};
    std::uint64_t index = 0;
    Fixture() {
        feed(ring, index, 100, 0.1);
    }
};

float covered(const chart::ChartRasterQuads& q) {
    float sum = 0.0f;
    for (std::uint32_t i = 0; i < q.count; ++i) {
        sum += q.quads[i].dst_width;
    }
    return sum;
}

bool same_quads(const chart::ChartRasterQuads& a, const chart::ChartRasterQuads& b) {
    if (a.count != b.count) {
        return false;
    }
    for (std::uint32_t i = 0; i < a.count; ++i) {
        if (a.quads[i].dst_x != b.quads[i].dst_x || a.quads[i].dst_width != b.quads[i].dst_width ||
            a.quads[i].u0 != b.quads[i].u0 || a.quads[i].u1 != b.quads[i].u1) {
            return false;
        }
    }
    return true;
}

void line_reveal_instants() {
    ColumnRasterizer rast;
    chart::LineChartRaster raster(rast, line_config(true));
    Fixture f;
    const chart::ChartRasterUpdate first = raster.update(f.ring);
    expect(first.changed && first.full && raster.animating(), "the first draw starts the reveal");
    expect(raster.quads().count == 0, "at t=0 nothing is revealed");
    for (const double want : {25.0, 50.0, 75.0}) {
        expect(raster.advance(250.0), "advance reports a change while revealing");
        const chart::ChartRasterUpdate u = raster.update(f.ring);
        expect(u.changed && !u.full && u.band_count == 0,
               "a reveal step changes the picture but rewrites no texel");
        const chart::ChartRasterQuads q = raster.quads();
        expect(near(covered(q), want), "the revealed width is the elapsed share of the data");
        for (std::uint32_t i = 0; i < q.count; ++i) {
            expect(near((q.quads[i].u1 - q.quads[i].u0) * kW, q.quads[i].dst_width),
                   "a cut quad keeps one texel per pixel");
        }
        expect(raster.animating(), "still revealing before the end");
    }
    expect(raster.advance(250.0), "the last step changes");
    expect(!raster.animating() &&
               same_quads(raster.quads(), chart::make_chart_raster_quads(kW, raster.wrap())),
           "after speed_ms the whole ring is drawn and the tween is idle");
    expect(raster.update(f.ring).changed, "the finishing step is reported once");
    expect(!raster.update(f.ring).changed && !raster.advance(16.0), "then the chart is idle");
}

void line_final_equals_static() {
    ColumnRasterizer rast_a;
    ColumnRasterizer rast_b;
    chart::LineChartRaster animated(rast_a, line_config(true));
    chart::LineChartRaster still(rast_b, line_config(false));
    Fixture f;
    (void)animated.update(f.ring);
    (void)still.update(f.ring);
    (void)animated.advance(5000.0);
    (void)animated.update(f.ring);
    expect(std::ranges::equal(animated.pixels(), still.pixels()),
           "animation never changes the retained pixels");
    expect(same_quads(animated.quads(), still.quads()) && animated.opacity() == 1.0f,
           "the final frame equals the static render (quads and opacity)");
    expect(!still.animating() && !still.advance(100.0) &&
               covered(still.quads()) == static_cast<float>(kW),
           "a chart with animation off shows everything at the first update");
}

void area_fade() {
    ColumnRasterizer rast;
    chart::LineChartRaster area(rast, line_config(true, true));
    chart::LineChartRaster line(rast, line_config(true, false));
    Fixture f;
    (void)area.update(f.ring);
    (void)line.update(f.ring);
    expect(near(area.opacity(), 0.0), "an area starts transparent");
    (void)area.advance(500.0);
    (void)line.advance(500.0);
    expect(near(area.opacity(), 0.5) && near(covered(area.quads()), 50.0),
           "an area fades in while it is revealed");
    expect(line.opacity() == 1.0f, "a plain line reveals at full opacity");
    (void)area.advance(500.0);
    expect(area.opacity() == 1.0f, "the area ends opaque");
}

void streaming_never_animates() {
    ColumnRasterizer rast;
    chart::LineChartRaster raster(rast, line_config(true));
    Fixture f;
    (void)raster.update(f.ring);
    (void)raster.advance(5000.0);
    (void)raster.update(f.ring);
    int redraws = 0;
    for (int i = 0; i < 20; ++i) {
        feed(f.ring, f.index, 1, 0.1);
        const chart::ChartRasterUpdate u = raster.update(f.ring);
        redraws += u.changed ? 1 : 0;
        expect(!raster.animating() && !raster.advance(16.0) && raster.opacity() == 1.0f &&
                   covered(raster.quads()) == static_cast<float>(kW),
               "an appended sample shows at once, no tween per sample");
    }
    expect(redraws == 20, "each sample still redraws its band");
}

void reduced_motion() {
    ColumnRasterizer rast;
    chart::LineChartRaster raster(rast, line_config(true));
    raster.set_reduced_motion(true);
    Fixture f;
    (void)raster.update(f.ring);
    expect(!raster.animating() && covered(raster.quads()) == static_cast<float>(kW),
           "reduced motion shows the end state at the first draw");

    chart::LineChartRaster mid(rast, line_config(true, true));
    (void)mid.update(f.ring);
    (void)mid.advance(200.0);
    expect(mid.animating() && mid.opacity() < 1.0f, "a second chart is mid-flight");
    mid.set_reduced_motion(true);
    expect(!mid.animating() && mid.update(f.ring).changed && mid.opacity() == 1.0f &&
               covered(mid.quads()) == static_cast<float>(kW),
           "flipping reduced motion mid-flight jumps to the end and redraws once");
}

void surface_idle_and_loop() {
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    ColumnRasterizer rast;
    auto still = chart::ChartSurface::make_line(*device, rast, line_config(false), 400, "s");
    auto live = chart::ChartSurface::make_area(*device, rast, line_config(true), 400, "a");
    std::uint64_t i1 = 0;
    std::uint64_t i2 = 0;
    feed(still->series(), i1, 100, 0.1);
    feed(live->series(), i2, 100, 0.1);
    expect(still->update().changed && !still->animating() && still->opacity() == 1.0f,
           "a static line surface draws once and does not animate");
    expect(live->update().changed && live->animating() && live->opacity() < 1.0f,
           "an animated area surface starts running");
    expect(!still->set_hover_point(10.0f, 10.0f) && !live->set_hover_point(10.0f, 10.0f),
           "line and area surfaces have no hover");

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    clock.advance(0.02);
    (void)loop.tick();
    loop.clear_render_dirty();
    for (int i = 0; i < 25; ++i) {
        clock.advance(0.02);
        const chart::ChartTweenTickResult r = chart::tick_chart_surface(*still, loop, 0.02);
        expect(!r.changed && !r.keep_awake && !loop.tick().should_render &&
                   !still->update().changed,
               "a static line never wakes the loop");
    }
    int frames = 0;
    int ticks = 0;
    while (live->animating() && ticks < 200) {
        clock.advance(0.02);
        const chart::ChartTweenTickResult r = chart::tick_chart_surface(*live, loop, 0.02);
        if (loop.tick().should_render) {
            ++frames;
            expect(live->update().changed, "each woken frame has a new picture");
        }
        loop.clear_render_dirty();
        expect(r.changed, "a running reveal reports a change each step");
        ++ticks;
    }
    expect(ticks == 50 && frames == 50, "1 s at 50 Hz wakes the loop 50 times, then stops");
    for (int i = 0; i < 5; ++i) {
        clock.advance(0.02);
        const chart::ChartTweenTickResult r = chart::tick_chart_surface(*live, loop, 0.02);
        expect(!r.changed && !r.keep_awake && !loop.tick().should_render && !live->update().changed,
               "a finished reveal is idle again");
    }
}

void host_damages_while_revealing() {
    using tessera::ui::Dirty;
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    ColumnRasterizer rast;
    auto live = chart::ChartSurface::make_line(*device, rast, line_config(true), 400, "l");
    std::uint64_t index = 0;
    feed(live->series(), index, 100, 0.1);
    tessera::ui::Node root{1};
    root.set_bounds({0, 0, 200, 100});
    tessera::ui::Node& node = root.add_child(std::make_unique<tessera::ui::Node>(2));
    node.set_bounds({0, 0, kW, 40});
    chart::ChartSurfaceHost host;
    expect(host.attach(node, *live), "the surface attaches");
    chart::ChartHostTick t = host.tick(0.0);
    expect(t.animating == 1 && host.animating(), "the first tick draws and the reveal runs");
    node.clear_dirty(Dirty::All);
    t = host.tick(0.25);
    expect(t.updated == 1 && t.damaged == 1 && t.bytes == 0 &&
               tessera::ui::has_flag(node.dirty(), Dirty::Paint),
           "a reveal step damages the box without uploading texels");
    for (int i = 0; i < 3; ++i) {
        t = host.tick(0.25);
    }
    expect(t.animating == 0 && !host.animating(), "the reveal ends after 1 s");
    node.clear_dirty(Dirty::All);
    t = host.tick(0.25);
    expect(t.updated == 0 && t.damaged == 0 && !tessera::ui::has_flag(node.dirty(), Dirty::Paint),
           "an idle host damages nothing");
}

} // namespace

int main() {
    line_reveal_instants();
    line_final_equals_static();
    area_fade();
    streaming_never_animates();
    reduced_motion();
    surface_idle_and_loop();
    host_damages_while_revealing();
    return finish("chart_line_anim");
}
