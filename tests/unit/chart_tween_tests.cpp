// SPDX-License-Identifier: MIT
//
// ChartTween: initial draw modes, update tween, per-item delay, options, hover, reduced motion,
// determinism, idle zero-wake and the runtime-loop bridge. All instants are fixed; no wall clock.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/chart/chart_tween.hpp"
#include "tessera/ui/chart/chart_tween_bridge.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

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

using namespace tessera::ui::chart;
using Record = ChartTweenRecord;

ChartAnimationOptions linear_options() {
    ChartAnimationOptions o;
    o.easing = {}; // Linear
    o.speed_ms = 1000.0;
    o.gradually = false;
    o.dynamic_speed_ms = 500.0;
    o.hover_ms = 100.0;
    return o;
}

std::vector<Record> bars() {
    std::vector<Record> r(3);
    for (std::size_t i = 0; i < 3; ++i) {
        r[i].key = i;
        r[i].rect = {10.0f + 20.0f * static_cast<float>(i), 20.0f, 10.0f,
                     80.0f}; // baseline y = 100
    }
    return r;
}

const ChartTweenBaseline kBase{ChartGrowAxis::Vertical, 100.0f};

void initial_grow_from_baseline() {
    ChartTween t(linear_options());
    const auto final_bars = bars();
    t.start(final_bars, ChartInitialDraw::Grow, kBase);
    expect(t.is_active(), "grow: active after start");
    expect(near(t.records()[0].rect.height, 0.0) && near(t.records()[0].rect.y, 100.0),
           "grow: t=0 bar is flat on the baseline");
    t.advance(500.0);
    expect(near(t.records()[0].rect.height, 40.0) && near(t.records()[0].rect.y, 60.0),
           "grow: t=500 ms linear is half height, bottom edge pinned to the baseline");
    expect(near(t.records()[0].rect.y + t.records()[0].rect.height, 100.0),
           "grow: bottom edge stays on the baseline");
    expect(t.records()[0].opacity == 1.0f, "grow: initial bars do not fade");
    t.advance(500.0);
    expect(!t.is_active(), "grow: inactive at end");
    expect(t.records()[2].rect.height == 80.0f && t.records()[2].rect.y == 20.0f,
           "grow: end state is exactly the final records");
}

void gradually_per_item_delay() {
    ChartAnimationOptions o = linear_options();
    o.gradually = true;
    o.gradually_delay_ms = 100.0;
    o.delay_ms = 50.0;
    ChartTween t(o);
    t.start(bars(), ChartInitialDraw::Grow, kBase);
    t.advance(50.0);
    expect(near(t.records()[0].rect.height, 0.0), "gradually: global delay holds item 0");
    t.advance(550.0); // elapsed 600: item0 (50..1050) 55%, item1 (150..) 45%, item2 (250..) 35%
    expect(near(t.records()[0].rect.height, 44.0, 0.01), "gradually: item 0 at 55%");
    expect(near(t.records()[1].rect.height, 36.0, 0.01), "gradually: item 1 at 45%");
    expect(near(t.records()[2].rect.height, 28.0, 0.01), "gradually: item 2 at 35%");
    expect(near(t.remaining_ms(), 650.0), "gradually: total 50 + 200 + 1000 = 1250, 600 elapsed");
    t.advance(1000.0);
    expect(!t.is_active() && t.records()[2].rect.height == 80.0f, "gradually: ends exactly");
}

void speed_option() {
    ChartAnimationOptions o = linear_options();
    o.speed_ms = 200.0;
    ChartTween t(o);
    t.start(bars(), ChartInitialDraw::Grow, kBase);
    t.advance(100.0);
    expect(near(t.records()[1].rect.height, 40.0), "speed: 200 ms run is half at 100 ms");
    t.advance(100.0);
    expect(!t.is_active(), "speed: done at 200 ms");
}

void easing_reused() {
    ChartAnimationOptions o = linear_options();
    o.easing = {tessera::ui::animation::EasingKind::CubicBezier, 0.42f, 0.0f, 0.58f, 1.0f};
    ChartTween t(o);
    t.start(bars(), ChartInitialDraw::Grow, kBase);
    t.advance(500.0);
    expect(near(t.records()[0].rect.height, 40.0, 0.05), "easing: ease-in-out is half at midpoint");
    ChartTween u(o);
    u.start(bars(), ChartInitialDraw::Grow, kBase);
    u.advance(250.0);
    expect(u.records()[0].rect.height < 20.0f, "easing: ease-in-out is slower than linear early");
}

void line_draw_dash_phase() {
    ChartTween t(linear_options());
    std::vector<Record> pts(2);
    pts[1].key = 1;
    pts[0].y = 10.0f;
    pts[1].y = 30.0f;
    t.start(pts, ChartInitialDraw::LineDraw);
    expect(t.line_progress() == 0.0f && near(t.line_dash_phase(200.0f), 200.0),
           "line: hidden at 0");
    expect(t.records()[1].y == 30.0f, "line: points are final from the start");
    t.advance(250.0);
    expect(near(t.line_progress(), 0.25) && near(t.line_dash_phase(200.0f), 150.0),
           "line: 25% drawn, dash phase = 0.75 * length");
    t.advance(750.0);
    expect(t.line_progress() == 1.0f && t.line_dash_phase(200.0f) == 0.0f && !t.is_active(),
           "line: fully drawn, phase 0, idle");
}

void sweep_sectors() {
    std::vector<Record> secs(2);
    secs[0].key = 0;
    secs[0].start_angle = 0.0f;
    secs[0].end_angle = 2.0f;
    secs[1].key = 1;
    secs[1].start_angle = 2.0f;
    secs[1].end_angle = 4.0f;
    ChartTween t(linear_options());
    t.start(secs, ChartInitialDraw::Sweep);
    expect(t.records()[0].end_angle == 0.0f && t.records()[1].start_angle == 0.0f,
           "sweep: nothing swept at 0");
    t.advance(250.0); // limit = 1.0
    expect(near(t.records()[0].end_angle, 1.0) && near(t.records()[1].start_angle, 1.0) &&
               near(t.records()[1].end_angle, 1.0),
           "sweep: first sector partly open, second not started");
    t.advance(500.0); // limit = 3.0
    expect(near(t.records()[0].end_angle, 2.0) && near(t.records()[1].end_angle, 3.0),
           "sweep: first complete, second half open");
    t.advance(250.0);
    expect(t.records()[1].end_angle == 4.0f && !t.is_active(), "sweep: exact end state");
}

void update_tween_matched_by_key() {
    ChartTween t(linear_options());
    t.start(bars(), ChartInitialDraw::None);
    expect(!t.is_active(), "none: final at once, idle");
    std::vector<Record> next = bars();
    next[0].rect.height = 40.0f;
    next[0].rect.y = 60.0f;
    t.update(next, kBase);
    expect(t.is_active() && near(t.records()[0].rect.height, 80.0),
           "update: starts from old value");
    t.advance(250.0);
    expect(near(t.records()[0].rect.height, 60.0), "update: halfway between old and new");
    expect(near(t.records()[1].rect.height, 80.0), "update: unchanged key stays");
    t.advance(250.0);
    expect(near(t.records()[0].rect.height, 40.0) && !t.is_active(), "update: lands on new data");
}

void update_added_and_removed() {
    ChartTween t(linear_options());
    t.start(bars(), ChartInitialDraw::None);
    std::vector<Record> next = bars();
    next.erase(next.begin() + 1); // key 1 removed
    Record added;
    added.key = 7;
    added.rect = {70.0f, 20.0f, 10.0f, 80.0f};
    next.push_back(added);
    t.update(next, kBase);
    expect(t.records().size() == 4, "update: removed item stays until its tween ends");
    const Record& leaving = t.records()[3];
    expect(leaving.key == 1 && leaving.life == Record::Life::Leaving, "update: leaving flagged");
    const Record& entering = t.records()[2];
    expect(entering.key == 7 && entering.life == Record::Life::Entering &&
               entering.opacity == 0.0f && entering.rect.height == 0.0f,
           "update: entering starts collapsed and transparent");
    t.advance(250.0);
    expect(near(t.records()[2].opacity, 0.5) && near(t.records()[2].rect.height, 40.0),
           "update: added grows and fades in");
    expect(near(t.records()[3].opacity, 0.5) && near(t.records()[3].rect.height, 40.0),
           "update: removed shrinks and fades out");
    t.advance(250.0);
    expect(t.records().size() == 3 && t.records()[2].key == 7 &&
               t.records()[2].life == Record::Life::Stable && t.records()[2].opacity == 1.0f,
           "update: removed dropped, added stable");
}

void update_interrupts_midflight() {
    ChartTween t(linear_options());
    t.start(bars(), ChartInitialDraw::None);
    std::vector<Record> a = bars();
    a[0].rect.height = 40.0f;
    t.update(a, kBase);
    t.advance(250.0); // 60
    std::vector<Record> b = bars();
    b[0].rect.height = 20.0f;
    t.update(b, kBase);
    expect(near(t.records()[0].rect.height, 60.0), "interrupt: continues from the current value");
    t.advance(500.0);
    expect(near(t.records()[0].rect.height, 20.0) && !t.is_active(), "interrupt: lands on newest");
}

void dynamic_off_snaps() {
    ChartAnimationOptions o = linear_options();
    o.dynamic = false;
    ChartTween t(o);
    t.start(bars(), ChartInitialDraw::None);
    std::vector<Record> next = bars();
    next[0].rect.height = 10.0f;
    next.pop_back();
    t.update(next, kBase);
    expect(!t.is_active() && t.records().size() == 2 && t.records()[0].rect.height == 10.0f,
           "dynamic off: update lands at once, removed items dropped");
}

void hover_emphasis() {
    ChartTween t(linear_options());
    t.start(bars(), ChartInitialDraw::None);
    t.set_hover(1, true);
    expect(t.is_active() && t.records()[1].emphasis == 0.0f, "hover: starts at 0, active");
    t.advance(50.0);
    expect(near(t.records()[1].emphasis, 0.5) && t.records()[0].emphasis == 0.0f,
           "hover: 50 ms of 100 ms is half emphasis");
    t.advance(50.0);
    expect(t.records()[1].emphasis == 1.0f && !t.is_active(), "hover: full emphasis, idle again");
    t.set_hover(2, true); // moving to another item releases the first
    t.advance(50.0);
    expect(near(t.records()[1].emphasis, 0.5) && near(t.records()[2].emphasis, 0.5),
           "hover: handover tweens out and in together");
    t.clear_hover();
    t.advance(100.0);
    expect(t.records()[1].emphasis == 0.0f && t.records()[2].emphasis == 0.0f && !t.is_active(),
           "hover: cleared returns to rest");
}

void hover_survives_update() {
    ChartTween t(linear_options());
    t.start(bars(), ChartInitialDraw::None);
    t.set_hover(0, true);
    t.advance(100.0);
    std::vector<Record> next = bars();
    next[0].rect.height = 40.0f;
    t.update(next, kBase);
    t.advance(100.0);
    expect(t.records()[0].emphasis == 1.0f, "hover: emphasis kept across an update");
}

void reduced_motion_and_disabled() {
    for (int mode = 0; mode < 2; ++mode) {
        ChartAnimationOptions o = linear_options();
        o.reduced_motion = mode == 0;
        o.enabled = mode != 1;
        ChartTween t(o);
        t.start(bars(), ChartInitialDraw::Grow, kBase);
        expect(!t.is_active() && t.records()[0].rect.height == 80.0f,
               "reduced/disabled: initial draw shows the end state at once");
        std::vector<Record> next = bars();
        next[1].rect.height = 5.0f;
        t.update(next, kBase);
        expect(!t.is_active() && t.records()[1].rect.height == 5.0f,
               "reduced/disabled: update at once");
        t.set_hover(0, true);
        expect(!t.is_active() && t.records()[0].emphasis == 1.0f,
               "reduced/disabled: hover at once");
        std::vector<Record> pts(1);
        t.start(pts, ChartInitialDraw::LineDraw);
        expect(t.line_progress() == 1.0f && !t.is_active(), "reduced/disabled: line fully drawn");
    }
    ChartTween t(linear_options());
    t.start(bars(), ChartInitialDraw::Grow, kBase);
    ChartAnimationOptions o = linear_options();
    o.reduced_motion = true;
    t.set_options(o);
    expect(!t.is_active() && t.records()[0].rect.height == 80.0f,
           "reduced: switching it on finishes a running tween");
}

void determinism_and_step_invariance() {
    auto run = [](int steps) {
        ChartTween t(linear_options());
        t.start(bars(), ChartInitialDraw::Grow, kBase);
        for (int i = 0; i < steps; ++i) {
            t.advance(600.0 / steps);
        }
        return t.records()[1].rect.height;
    };
    expect(run(1) == run(1), "determinism: same inputs, same bits");
    expect(near(run(1), run(6), 1e-3) && near(run(1), run(60), 1e-3),
           "determinism: any fixed-step split reaches the same state");
}

void idle_does_nothing() {
    ChartTween t(linear_options());
    expect(!t.is_active() && t.remaining_ms() == 0.0, "idle: new tween inactive");
    expect(!t.advance(16.0), "idle: advance reports no change");
    t.start(bars(), ChartInitialDraw::None);
    expect(!t.advance(16.0) && !t.is_active(), "idle: settled tween reports no change");
    expect(!t.advance(0.0) && !t.advance(-5.0) && !t.advance(std::nan("")),
           "idle: zero, negative and NaN dt are ignored");
    t.start(bars(), ChartInitialDraw::Grow, kBase);
    expect(!t.advance(0.0) && !t.advance(std::nan("")) && near(t.remaining_ms(), 1000.0),
           "active: zero and NaN dt do not move time");
    t.finish();
    expect(!t.is_active() && t.records()[0].rect.height == 80.0f, "finish: jumps to the end state");
}

void bridge_requests_frames_only_while_active() {
    using tessera::runtime::ManualClock;
    using tessera::runtime::RuntimeLoop;
    ManualClock clock;
    RuntimeLoop loop(clock);
    ChartTween t(linear_options());
    t.start(bars(), ChartInitialDraw::None);

    // Drain whatever the loop wants first (an initial frame), then prove an idle chart adds none.
    clock.advance(0.02);
    loop.tick();
    loop.clear_render_dirty();
    for (int i = 0; i < 5; ++i) {
        clock.advance(0.02);
        const ChartTweenTickResult r = tick_chart_tween(t, loop, 0.02);
        const auto tick = loop.tick();
        expect(!r.changed && !r.keep_awake && !tick.should_render,
               "bridge: idle chart never wakes");
    }

    t.start(bars(), ChartInitialDraw::Grow, kBase);
    int frames = 0;
    int ticks = 0;
    while (t.is_active() && ticks < 200) {
        clock.advance(0.02);
        const ChartTweenTickResult r = tick_chart_tween(t, loop, 0.02);
        expect(r.changed, "bridge: a running tween reports a change each step");
        const auto tick = loop.tick();
        if (tick.should_render) {
            ++frames;
        }
        loop.clear_render_dirty();
        ++ticks;
    }
    expect(ticks == 50 && frames == 50, "bridge: 1 s at 50 Hz wakes the loop 50 times");
    expect(t.records()[0].rect.height == 80.0f, "bridge: ends on the final state");

    clock.advance(0.02);
    const ChartTweenTickResult after = tick_chart_tween(t, loop, 0.02);
    const auto idle_tick = loop.tick();
    expect(!after.changed && !after.keep_awake && !idle_tick.should_render,
           "bridge: after the end the chart is idle again (zero presents)");
}

} // namespace

int main() {
    initial_grow_from_baseline();
    gradually_per_item_delay();
    speed_option();
    easing_reused();
    line_draw_dash_phase();
    sweep_sectors();
    update_tween_matched_by_key();
    update_added_and_removed();
    update_interrupts_midflight();
    dynamic_off_snaps();
    hover_emphasis();
    hover_survives_update();
    reduced_motion_and_disabled();
    determinism_and_step_invariance();
    idle_does_nothing();
    bridge_requests_frames_only_while_active();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("chart_tween: ok");
    return 0;
}
