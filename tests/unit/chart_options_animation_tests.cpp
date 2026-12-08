// SPDX-License-Identifier: MIT
//
// Options chart animation (docs/design/chart-apexcharts-parity.md section 3): the animations
// record and its validation, the initial Grow draw of bars and scatter marks at fixed instants,
// the final frame equal to a never-animated chart, the set_spec tween by source index, reduced
// motion, and the idle chart that wakes nothing. Time is an explicit dt (the loop tests use a
// ManualClock); no wall clock. Pixels are covered by tests/gpu/chart_options_golden_tests.cpp.

#include "tessera/rendering/null/null_device.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/chart/chart_tween_bridge.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"
#include "tessera/ui/dirty.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <expected>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace tessera::ui::chart;
namespace path = tessera::rendering::path;
namespace rhi = tessera::rendering::rhi;

int g_failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

bool near(double a, double b, double tol = 1e-3) {
    return std::fabs(a - b) <= tol;
}

// Keeps a copy of the last shapes it was asked to draw, so a test compares scenes, not pixels.
class RecordingRasterizer final : public path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "recording";
    }
    [[nodiscard]] std::expected<path::RasterStats, path::RasterError>
    rasterize(std::span<const path::PathShape> shapes, const path::RasterTarget&) override {
        ++calls;
        last.assign(shapes.begin(), shapes.end());
        return path::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
    int calls = 0;
    std::vector<path::PathShape> last;
};

// Every coordinate and colour of the shapes, so two scenes compare exactly.
std::vector<float> fingerprint(const std::vector<path::PathShape>& shapes) {
    std::vector<float> out;
    for (const path::PathShape& s : shapes) {
        out.push_back(-1.0f);
        if (s.paint.fill.has_value()) {
            out.insert(out.end(),
                       {static_cast<float>(s.paint.fill->r), static_cast<float>(s.paint.fill->g),
                        static_cast<float>(s.paint.fill->b), static_cast<float>(s.paint.fill->a)});
        }
        for (const path::PathSegment& seg : s.path.segments) {
            out.insert(out.end(), {static_cast<float>(seg.kind), seg.p0.x, seg.p0.y, seg.p1.x,
                                   seg.p1.y, seg.p2.x, seg.p2.y});
        }
    }
    return out;
}

constexpr std::uint32_t kW = 200;
constexpr std::uint32_t kH = 108;

// Linear easing, 1 s initial draw, no stagger, 0.5 s update: the instants are exact fractions.
ChartAnimationOptions linear_animations() {
    ChartAnimationOptions a;
    a.enabled = true;
    a.easing = {};
    a.speed_ms = 1000.0;
    a.gradually = false;
    a.dynamic_speed_ms = 500.0;
    return a;
}

ChartSpec bar_spec(std::vector<std::vector<double>> series, bool animated = true) {
    ChartSpec spec;
    spec.type = ChartType::Bar;
    for (std::size_t i = 0; i < series.size(); ++i) {
        spec.series.push_back({"S" + std::to_string(i + 1), std::move(series[i]), {}});
    }
    spec.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    if (animated) {
        spec.options.animations = linear_animations();
    }
    return spec;
}

ChartSpec scatter_spec(bool animated = true) {
    ChartSpec spec;
    spec.type = ChartType::Scatter;
    spec.series = {{"A", {}, {{1, 2}, {2, 5}, {3, 3}}}};
    spec.options.animations = animated ? linear_animations() : chart_animations_off();
    return spec;
}

OptionsChartConfig config_for(const ChartSpec& spec) {
    OptionsChartConfig c;
    c.width = kW;
    c.height = kH;
    c.spec = spec;
    return c;
}

// The static scene a never-animated chart draws.
std::vector<float> static_fingerprint(ChartSpec spec) {
    spec.options.animations = chart_animations_off();
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config_for(spec));
    (void)raster.update();
    return fingerprint(rec.last);
}

bool has_code(const std::vector<ChartDiagnostic>& d, const char* code, const char* at = nullptr) {
    return std::ranges::any_of(d, [&](const ChartDiagnostic& x) {
        return x.code == code && (at == nullptr || x.path == at) &&
               x.severity == ChartDiagnosticSeverity::Error;
    });
}

void validation() {
    ChartSpec spec = bar_spec({{1, 2, 3}});
    expect(!has_chart_errors(validate_chart_options(spec)), "valid animations pass");
    expect(!ChartSpec{}.options.animations.enabled,
           "a record animates only when it opts in (the host must drive it)");

    spec.options.animations.speed_ms = -1.0;
    expect(has_code(validate_chart_options(spec), "TESSERA_CHART_ANIMATION",
                    "options.animations.speed_ms"),
           "a negative speed is an error naming its path");
    spec.options.animations = linear_animations();
    spec.options.animations.delay_ms = kMaxChartAnimationMs + 1.0;
    expect(has_code(validate_chart_options(spec), "TESSERA_CHART_ANIMATION",
                    "options.animations.delay_ms"),
           "a delay over the bound is an error");
    spec.options.animations = linear_animations();
    spec.options.animations.dynamic_speed_ms = std::nan("");
    expect(has_code(validate_chart_options(spec), "TESSERA_CHART_ANIMATION",
                    "options.animations.dynamic_speed_ms"),
           "a non-finite time is an error");
    spec.options.animations = linear_animations();
    spec.options.animations.speed_ms = 0.0;
    spec.options.animations.delay_ms = kMaxChartAnimationMs;
    expect(!has_chart_errors(validate_chart_options(spec)), "zero and the bound itself are valid");

    RecordingRasterizer rec;
    spec.options.animations.speed_ms = -5.0;
    bool threw = false;
    try {
        OptionsChartRaster raster(rec, config_for(spec));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "a raster refuses bad animation times");
}

void bar_grow_instants() {
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config_for(bar_spec({{10, -5, 20, 15}})));
    expect(raster.update().changed, "the first update draws");
    const float base = raster.scene().baseline;
    const std::vector<ChartTweenRecord> final_records = options_chart_records(raster.scene());
    expect(raster.animating() && final_records.size() == 4, "the initial draw is running");
    expect(rec.last.size() == raster.scene().static_shapes,
           "t=0: the bars are flat, only grid and axes are drawn");
    for (const ChartTweenRecord& r : raster.tween().records()) {
        expect(near(r.rect.height, 0.0) && near(r.rect.y, base),
               "t=0: every bar sits on the baseline");
    }

    const double fractions[] = {0.25, 0.5};
    double done = 0.0;
    for (const double f : fractions) {
        expect(raster.advance((f - done) * 1000.0), "advance reports a change");
        done = f;
        expect(raster.update().changed, "the update redraws the tweened bars");
        const auto records = raster.tween().records();
        expect(records.size() == final_records.size(), "one record per bar");
        for (std::size_t i = 0; i < records.size(); ++i) {
            const double want_h = final_records[i].rect.height * f;
            expect(near(records[i].rect.height, want_h), "bar height is the linear fraction");
            const double edge = final_records[i].rect.y < base
                                    ? records[i].rect.y + records[i].rect.height // grows up
                                    : records[i].rect.y;                         // grows down
            expect(near(edge, base), "the edge on the baseline stays pinned");
        }
        expect(rec.last.size() > raster.scene().static_shapes, "bars are drawn mid-flight");
    }
    expect(raster.animating(), "still running at 50%");

    expect(raster.advance(500.0), "the last steps change the bars");
    expect(raster.advance(0.0) == false, "a zero dt does nothing");
    expect(raster.update().changed, "the end frame redraws");
    expect(!raster.animating(), "the tween ends at 1 s");
    expect(fingerprint(rec.last) == fingerprint(raster.scene().shapes) &&
               fingerprint(rec.last) == static_fingerprint(bar_spec({{10, -5, 20, 15}})),
           "the final frame is bit-identical to the non-animated scene");
    const int calls = rec.calls;
    expect(!raster.advance(100.0) && !raster.update().changed && rec.calls == calls,
           "a finished chart does no further work");
}

void records_equal_final_scene() {
    RecordingRasterizer rec;
    for (const ChartSpec& spec : {bar_spec({{10, -5, 20, 15}, {5, 8, -3, 2}}), scatter_spec()}) {
        OptionsChartRaster raster(rec, config_for(spec));
        (void)raster.update();
        const auto records = options_chart_records(raster.scene());
        expect(fingerprint(options_chart_animated_shapes(raster.spec(), raster.scene(), records)) ==
                   fingerprint(raster.scene().shapes),
               "shapes from the final records equal the static scene");
    }
    ChartSpec stacked = bar_spec({{10, 5, 20, 15}, {5, 8, 3, 2}});
    stacked.options.bar.stacked = true;
    stacked.options.bar.horizontal = true;
    OptionsChartRaster raster(rec, config_for(stacked));
    (void)raster.update();
    expect(raster.scene().horizontal && raster.tween().records().front().rect.width == 0.0f &&
               near(raster.tween().records().front().rect.x, raster.scene().baseline),
           "horizontal bars grow along x from the zero line");
    expect(raster.advance(2000.0) && raster.update().changed && !raster.animating() &&
               fingerprint(rec.last) == static_fingerprint(stacked),
           "stacked horizontal ends on the static scene");
}

void scatter_grow_instants() {
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config_for(scatter_spec()));
    (void)raster.update();
    const std::vector<ChartTweenRecord> final_records = options_chart_records(raster.scene());
    expect(final_records.size() == 3 && raster.animating(), "three marks animate");
    expect(raster.tween().records()[0].radius == 0.0f &&
               rec.last.size() == raster.scene().static_shapes,
           "t=0: marks have radius 0 and draw nothing");
    OptionsChartRaster second(rec, config_for(scatter_spec()));
    (void)second.update();
    (void)second.advance(250.0);
    (void)second.update();
    for (std::size_t i = 0; i < 3; ++i) {
        expect(near(second.tween().records()[i].radius, final_records[i].radius * 0.25),
               "t=25%: radius is a quarter");
        expect(near(second.tween().records()[i].center.x, final_records[i].center.x) &&
                   near(second.tween().records()[i].center.y, final_records[i].center.y),
               "marks grow in place");
    }
    expect(rec.last.size() == second.scene().static_shapes + 1, "t=25%: the series draws");
    (void)second.advance(250.0);
    (void)second.update();
    expect(near(second.tween().records()[1].radius, final_records[1].radius * 0.5),
           "t=50%: radius is half");
    (void)second.advance(500.0);
    (void)second.update();
    expect(fingerprint(rec.last) == static_fingerprint(scatter_spec()),
           "the final scatter frame equals the static scene");
}

void gradually_stagger() {
    ChartSpec spec = bar_spec({{10, 20, 30, 40}});
    spec.options.animations.gradually = true;
    spec.options.animations.gradually_delay_ms = 100.0;
    spec.options.animations.delay_ms = 50.0;
    RecordingRasterizer rec;
    OptionsChartRaster raster(rec, config_for(spec));
    (void)raster.update();
    const auto final_records = options_chart_records(raster.scene());
    (void)raster.advance(150.0); // bar 0: 100 ms in, bar 1: 0 ms, the rest not started
    const auto r = raster.tween().records();
    expect(near(r[0].rect.height, final_records[0].rect.height * 0.1) &&
               near(r[1].rect.height, 0.0) && near(r[3].rect.height, 0.0),
           "delay and the per-bar stagger offset each bar");
    (void)raster.advance(10000.0);
    (void)raster.update();
    expect(!raster.animating() && fingerprint(rec.last) == static_fingerprint(spec),
           "a staggered draw also ends on the static scene");
}

void set_spec_tween() {
    RecordingRasterizer rec;
    const ChartSpec first = bar_spec({{10, 20, 30}});
    OptionsChartRaster raster(rec, config_for(first));
    (void)raster.update();
    (void)raster.advance(5000.0);
    (void)raster.update();
    expect(!raster.animating(), "the initial draw is over");
    const OptionsChartScene old_scene = raster.scene();

    // Q1 changes, Q2 is removed from the data tail (3 categories to 4 with Q4 added, Q3 kept).
    ChartSpec next = bar_spec({{20, 20, 10, 40}});
    expect(raster.set_spec(next), "the new spec is accepted");
    expect(raster.update().changed && raster.animating(), "set_spec starts a tween");
    const OptionsChartScene new_scene = build_options_chart_scene(next, kW, kH);
    const auto old_records = options_chart_records(old_scene);
    const auto new_records = options_chart_records(new_scene);
    expect(near(raster.tween().records()[0].rect.height, old_records[0].rect.height) &&
               near(raster.tween().records()[0].rect.y, old_records[0].rect.y),
           "t=0: the old geometry is still drawn");

    (void)raster.advance(250.0); // 50% of 500 ms
    (void)raster.update();
    const auto mid = raster.tween().records();
    expect(mid.size() == 4, "four bars: three matched plus one entering");
    expect(
        near(mid[0].rect.height, (old_records[0].rect.height + new_records[0].rect.height) / 2) &&
            near(mid[0].rect.y, (old_records[0].rect.y + new_records[0].rect.y) / 2),
        "a matched bar interpolates old to new by source index");
    expect(mid[3].life == ChartTweenRecord::Life::Entering && near(mid[3].opacity, 0.5) &&
               near(mid[3].rect.height, new_records[3].rect.height * 0.5),
           "an added bar grows and fades in");
    (void)raster.advance(250.0);
    (void)raster.update();
    expect(!raster.animating() && fingerprint(rec.last) == static_fingerprint(next),
           "the tween ends on the static scene of the new spec");

    // Removal: back to two categories; the dropped bars shrink and fade, then are gone.
    ChartSpec fewer = bar_spec({{20, 20}});
    expect(raster.set_spec(fewer) && raster.update().changed, "a smaller spec");
    (void)raster.advance(250.0);
    (void)raster.update();
    const auto leaving = raster.tween().records();
    const std::size_t gone =
        static_cast<std::size_t>(std::ranges::count_if(leaving, [](const ChartTweenRecord& r) {
            return r.life == ChartTweenRecord::Life::Leaving;
        }));
    expect(gone == 2 && leaving.size() == 4 && !rec.last.empty(),
           "removed bars are kept as leaving");
    (void)raster.advance(300.0);
    (void)raster.update();
    expect(raster.tween().records().size() == 2 &&
               fingerprint(rec.last) == static_fingerprint(fewer),
           "leaving bars are dropped at the end");

    // The same spec again, and an invalidate: nothing tweens.
    expect(raster.set_spec(fewer) && raster.update().changed && !raster.animating(),
           "an equal spec runs no tween");
    raster.invalidate();
    expect(raster.update().changed && !raster.animating(), "invalidate redraws without a tween");

    // dynamic: false snaps.
    ChartSpec snap = bar_spec({{5, 6}});
    snap.options.animations.dynamic = false;
    expect(raster.set_spec(snap) && raster.update().changed && !raster.animating() &&
               fingerprint(rec.last) == static_fingerprint(snap),
           "dynamic false shows the new data at once");
}

void reduced_motion_end_state() {
    RecordingRasterizer rec;
    const ChartSpec spec = bar_spec({{10, -5, 20, 15}});
    OptionsChartRaster host(rec, config_for(spec));
    host.set_reduced_motion(true);
    (void)host.update();
    expect(!host.animating() && fingerprint(rec.last) == static_fingerprint(spec),
           "host reduced motion: the first frame is the end state");
    expect(host.set_spec(bar_spec({{1, 2, 3, 4}})) && host.update().changed && !host.animating(),
           "host reduced motion: updates snap too");

    ChartSpec own = spec;
    own.options.animations.reduced_motion = true;
    OptionsChartRaster by_spec(rec, config_for(own));
    (void)by_spec.update();
    expect(!by_spec.animating() && fingerprint(rec.last) == static_fingerprint(spec),
           "animations.reduced_motion in the record shows the end state");

    OptionsChartRaster mid(rec, config_for(spec));
    (void)mid.update();
    (void)mid.advance(300.0);
    expect(mid.animating(), "running before the preference flips");
    mid.set_reduced_motion(true);
    expect(!mid.animating() && mid.update().changed &&
               fingerprint(rec.last) == static_fingerprint(spec),
           "turning reduced motion on mid-flight jumps to the end and redraws");

    ChartSpec off = spec;
    off.options.animations.enabled = false;
    OptionsChartRaster disabled(rec, config_for(off));
    (void)disabled.update();
    expect(!disabled.animating() && !disabled.advance(100.0), "enabled false animates nothing");
}

void idle_wakes_nothing() {
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    RecordingRasterizer rec;
    auto stat = ChartSurface::make_options(*device, rec, config_for(bar_spec({{1, 2, 3}}, false)),
                                           "static");
    expect(stat->update().changed && !stat->animating(), "a static chart draws once");
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    clock.advance(0.02);
    (void)loop.tick();
    loop.clear_render_dirty();
    const int draws = rec.calls;
    for (int i = 0; i < 25; ++i) {
        clock.advance(0.02);
        const ChartTweenTickResult r = tick_chart_surface(*stat, loop, 0.02);
        const auto tick = loop.tick();
        expect(!r.changed && !r.keep_awake && !tick.should_render && !stat->update().changed,
               "a static chart never wakes the loop and never presents");
    }
    expect(rec.calls == draws, "no redraw of a static chart");

    auto live = ChartSurface::make_options(*device, rec, config_for(bar_spec({{1, 2, 3}})), "live");
    expect(live->update().changed && live->animating(), "an animated chart starts running");
    int frames = 0;
    int ticks = 0;
    while (live->animating() && ticks < 200) {
        clock.advance(0.02);
        const ChartTweenTickResult r = tick_chart_surface(*live, loop, 0.02);
        const auto tick = loop.tick();
        if (tick.should_render) {
            ++frames;
            expect(live->update().changed, "each woken frame has a new image");
        }
        loop.clear_render_dirty();
        expect(r.changed, "a running tween reports a change each step");
        ++ticks;
    }
    expect(ticks == 50 && frames == 50, "1 s at 50 Hz wakes the loop 50 times, then stops");
    for (int i = 0; i < 5; ++i) {
        clock.advance(0.02);
        const ChartTweenTickResult r = tick_chart_surface(*live, loop, 0.02);
        const auto tick = loop.tick();
        expect(!r.changed && !r.keep_awake && !tick.should_render && !live->update().changed,
               "after the end the chart is idle again");
    }
    live->set_reduced_motion(true);
    expect(!live->animating(), "reduced motion on an idle surface changes nothing");
}

void host_drives_the_tween() {
    using tessera::ui::Dirty;
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    RecordingRasterizer rec;
    auto surface = ChartSurface::make_options(*device, rec, config_for(bar_spec({{1, 2, 3}})), "c");
    auto still =
        ChartSurface::make_options(*device, rec, config_for(bar_spec({{1, 2, 3}}, false)), "s");
    tessera::ui::Node root{1};
    root.set_bounds({0, 0, 400, 200});
    tessera::ui::Node& a = root.add_child(std::make_unique<tessera::ui::Node>(2));
    tessera::ui::Node& b = root.add_child(std::make_unique<tessera::ui::Node>(3));
    a.set_bounds({0, 0, kW, kH});
    b.set_bounds({200, 0, kW, kH});
    ChartSurfaceHost host;
    expect(host.attach(a, *surface) && host.attach(b, *still), "both surfaces attach");
    ChartHostTick t = host.tick(0.0);
    expect(t.updated == 2 && t.animating == 1 && host.animating(), "the first tick draws both");
    a.clear_dirty(Dirty::All);
    b.clear_dirty(Dirty::All);
    t = host.tick(0.25);
    expect(t.updated == 1 && t.damaged == 1 && t.animating == 1 &&
               tessera::ui::has_flag(a.dirty(), Dirty::Paint) &&
               !tessera::ui::has_flag(b.dirty(), Dirty::Paint),
           "an animating chart damages only its own box each tick");
    for (int i = 0; i < 3; ++i) {
        t = host.tick(0.25);
    }
    expect(t.animating == 0 && !host.animating(), "the animation ends after 1 s");
    a.clear_dirty(Dirty::All);
    t = host.tick(0.25);
    expect(t.updated == 0 && t.damaged == 0 && t.animating == 0 &&
               !tessera::ui::has_flag(a.dirty(), Dirty::Paint),
           "an idle host damages and wakes nothing");
}

} // namespace

int main() {
    validation();
    bar_grow_instants();
    records_equal_final_scene();
    scatter_grow_instants();
    gradually_stagger();
    set_spec_tween();
    reduced_motion_end_state();
    idle_wakes_nothing();
    host_drives_the_tween();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("chart_options_animation: ok");
    return 0;
}
