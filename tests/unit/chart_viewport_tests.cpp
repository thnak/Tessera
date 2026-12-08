// SPDX-License-Identifier: MIT
//
// ChartViewport (zoom and pan with tween and reduced motion), ChartBrush (selection window,
// handles, keyboard) and the spec windowing (chart_window.hpp). Pure units: fixed instants, no wall
// clock.

#include "tessera/ui/chart/chart_brush.hpp"
#include "tessera/ui/chart/chart_viewport.hpp"
#include "tessera/ui/chart/chart_window.hpp"

#include <cmath>
#include <cstdio>

namespace {

int g_failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

bool near(double a, double b, double tol = 1e-6) {
    return std::fabs(a - b) <= tol;
}

using namespace tessera::ui::chart;

ChartAnimationOptions linear(double ms) {
    ChartAnimationOptions a;
    a.enabled = true;
    a.easing = {};
    a.dynamic_speed_ms = ms;
    return a;
}

void zoom_keeps_the_anchor() {
    ChartViewport v({0, 100}, {0, 10}, ChartZoomType::X, 0.05);
    expect(!v.zoomed(), "starts at the full domain");
    expect(v.zoom_at(2.0, 0.25, 0.5), "zoom in changes the window");
    expect(near(v.window_x().span(), 50.0), "span halves");
    expect(near(v.window_x().lo + 0.25 * v.window_x().span(), 25.0),
           "the data under the pointer stays");
    expect(v.window_y() == ChartWindow(0, 10), "an x zoom leaves y alone");
    expect(v.zoomed(), "zoomed now");
    // Past the edge: the anchor at the left border keeps the window inside the domain.
    expect(v.zoom_at(2.0, 0.0, 0.5), "zoom again");
    expect(near(v.window_x().lo, 0.0) || v.window_x().lo >= 0.0, "window stays inside");
    expect(v.window_x().hi <= 100.0 + 1e-9, "window stays inside (hi)");
}

void zoom_types() {
    ChartViewport vy({0, 100}, {0, 10}, ChartZoomType::Y);
    expect(vy.zoom_at(2.0, 0.5, 0.5), "y zoom");
    expect(vy.window_x() == ChartWindow(0, 100) && near(vy.window_y().span(), 5.0),
           "y zoom leaves x alone");
    ChartViewport vxy({0, 100}, {0, 10}, ChartZoomType::XY);
    expect(vxy.zoom_at(4.0, 0.5, 0.5), "xy zoom");
    expect(near(vxy.window_x().span(), 25.0) && near(vxy.window_y().span(), 2.5), "both axes zoom");
}

void clamps() {
    ChartViewport v({0, 100}, {0, 10}, ChartZoomType::X, 0.1);
    (void)v.zoom_at(1000.0, 0.5, 0.5);
    expect(near(v.window_x().span(), 10.0), "min span clamps the zoom");
    expect(!v.zoom_at(1000.0, 0.5, 0.5), "already at the clamp: nothing changes");
    expect(v.zoom_at(0.0001, 0.5, 0.5) && v.window_x() == ChartWindow(0, 100),
           "zooming out stops at the full domain");
    expect(!v.zoom_at(0.0, 0.5, 0.5) && !v.zoom_at(std::nan(""), 0.5, 0.5),
           "bad factors are refused");
    expect(!v.wheel(1.0, 0.5, 0.5, 1.0), "a wheel step must exceed 1");
}

void pan_follows_the_drag() {
    ChartViewport v({0, 100}, {0, 10}, ChartZoomType::XY, 0.1);
    (void)v.zoom_at(4.0, 0.5, 0.5);
    const double lo = v.window_x().lo;
    expect(v.pan(0.5, 0.0), "pan");
    expect(near(v.window_x().lo, lo - 12.5),
           "dragging right moves the window left (content follows)");
    expect(v.pan(-10.0, 0.0), "a huge pan");
    expect(near(v.window_x().hi, 100.0), "pan clamps at the domain end");
    const double ylo = v.window_y().lo;
    expect(v.pan(0.0, 0.5) && v.window_y().lo < ylo, "dragging up moves the y window down");
    expect(!v.animating(), "a pan snaps");
}

void pinch_from_the_start_window() {
    ChartViewport v({0, 100}, {0, 10}, ChartZoomType::X, 0.05);
    v.begin_pinch();
    expect(v.pinch(2.0, 0.5, 0.5) && near(v.window_x().span(), 50.0),
           "pinch scale 2 halves the span");
    expect(v.pinch(4.0, 0.5, 0.5) && near(v.window_x().span(), 25.0),
           "the scale is relative to the start window, not cumulative");
    expect(v.pinch(1.0, 0.5, 0.5) && v.window_x() == ChartWindow(0, 100),
           "scale 1 returns to the start");
    expect(!v.pinch(-1.0, 0.5, 0.5), "a bad scale is refused");
}

void tween_instants() {
    ChartViewport v({0, 100}, {0, 10}, ChartZoomType::X, 0.05);
    v.set_animation(linear(400.0));
    expect(v.zoom_at(2.0, 0.0, 0.5), "animated zoom");
    expect(v.animating() && v.window_x() == ChartWindow(0, 100), "starts at the old window");
    expect(near(v.target_x().span(), 50.0), "the target is set at once");
    expect(v.advance(100.0) && near(v.window_x().hi, 87.5), "25 percent");
    expect(v.advance(100.0) && near(v.window_x().hi, 75.0), "50 percent");
    expect(!v.advance(0.0) && !v.advance(-5.0) && !v.advance(std::nan("")), "bad dt does nothing");
    expect(v.advance(1000.0) && v.window_x() == ChartWindow(0, 50) && !v.animating(),
           "ends at the target");
    expect(!v.advance(10.0), "an idle viewport does nothing");
    expect(v.reset() && v.animating(), "reset animates back");
    (void)v.advance(10000.0);
    expect(v.window_x() == ChartWindow(0, 100) && !v.zoomed(), "reset restores the full domain");
}

void reduced_motion_and_disabled() {
    ChartViewport v({0, 100}, {0, 10});
    ChartAnimationOptions a = linear(400.0);
    a.reduced_motion = true;
    v.set_animation(a);
    expect(v.zoom_at(2.0, 0.5, 0.5) && !v.animating() && near(v.window_x().span(), 50.0),
           "reduced motion snaps");
    v.set_animation(chart_animations_off());
    expect(v.reset() && !v.animating() && v.window_x() == ChartWindow(0, 100),
           "animations off snaps");
}

void domain_change() {
    ChartViewport v({0, 100}, {0, 10}, ChartZoomType::X, 0.05);
    (void)v.zoom_at(4.0, 1.0, 0.5);
    v.set_domain({0, 60}, {0, 10});
    expect(v.window_x().hi <= 60.0 && v.window_x().span() > 0.0,
           "the window is clamped into a smaller domain");
    v.set_domain({200, 300}, {0, 10});
    expect(v.window_x() == ChartWindow(200, 300), "a window outside the new domain resets");
}

void brush_model() {
    ChartBrush b({0, 100}, 0.05, 0.1);
    expect(!b.selected() && b.hit(50, 1) == ChartBrushHandle::Outside, "no selection yet");
    expect(b.begin_drag(ChartBrushHandle::Outside, 20) && b.drag_to(60), "drag a new selection");
    expect(b.window() == ChartWindow(20, 60) && b.end_drag(), "selection 20..60");
    expect(b.hit(20.5, 1) == ChartBrushHandle::Start && b.hit(59, 1) == ChartBrushHandle::End,
           "handles");
    expect(b.hit(40, 1) == ChartBrushHandle::Body && b.hit(80, 1) == ChartBrushHandle::Outside,
           "body and outside");
    expect(b.begin_drag(ChartBrushHandle::Start, 20) && b.drag_to(10), "drag the start out");
    expect(b.window() == ChartWindow(10, 60), "start moved");
    (void)b.drag_to(99);
    expect(b.window().lo <= 60.0 - 5.0 + 1e-9, "the start stops at the min span");
    (void)b.end_drag();
    expect(b.begin_drag(ChartBrushHandle::Body, 30), "grab the body");
    (void)b.drag_to(1000);
    expect(near(b.window().hi, 100.0), "the body stops at the domain end");
    (void)b.end_drag();
    expect(!b.drag_to(5) && !b.begin_drag(ChartBrushHandle::None, 1), "no drag without a handle");
}

void brush_keyboard() {
    ChartBrush b({0, 100}, 0.05, 0.1);
    expect(b.set_window({40, 60}), "set window");
    expect(b.step(ChartBrushStep::MoveRight) && b.window() == ChartWindow(50, 70),
           "move right by a step");
    expect(b.step(ChartBrushStep::MoveLeft) && b.window() == ChartWindow(40, 60), "move left");
    expect(b.step(ChartBrushStep::GrowEnd) && b.window() == ChartWindow(40, 70), "grow end");
    expect(b.step(ChartBrushStep::ShrinkEnd) && b.window() == ChartWindow(40, 60), "shrink end");
    expect(b.step(ChartBrushStep::GrowStart) && b.window() == ChartWindow(30, 60), "grow start");
    expect(b.step(ChartBrushStep::ShrinkStart) && b.window() == ChartWindow(40, 60),
           "shrink start");
    expect(b.step(ChartBrushStep::SelectAll) && !b.selected(), "select all");
    expect(!b.step(ChartBrushStep::MoveLeft), "nothing moves at the edge");
    expect(!b.set_window({5, 5}) && !b.set_window({std::nan(""), 3}),
           "invalid windows are refused");
    ChartBrush c({0, 100}, 0.5, 0.1);
    expect(!c.set_window({10, 20}), "narrower than the min span is refused");
}

ChartSpec bars() {
    ChartSpec s;
    s.type = ChartType::Bar;
    s.series = {{"A", {1, 2, 3, 4, 5, 6, 7, 8}, {}}, {"B", {2, 1, 4, 3, 6, 5, 8, 7}, {}}};
    s.options.xaxis.categories = {"a", "b", "c", "d", "e", "f", "g", "h"};
    return s;
}

void windowing() {
    const ChartSpec spec = bars();
    const ChartDomain d = chart_domain(spec);
    expect(d.x == ChartWindow(0, 8) && d.y == ChartWindow(0, 8),
           "category domain, zero included for bars");
    ChartWindowedSpec full = apply_chart_window(spec, d, d.x, d.y, false);
    expect(full.spec.series[0].data.size() == 8 && !full.spec.options.yaxis.min &&
               full.category_offset == 0,
           "the full window changes nothing");
    ChartWindowedSpec w = apply_chart_window(spec, d, {2.2, 5.5}, d.y, false);
    expect(w.category_offset == 2 && w.spec.series[0].data.size() == 4, "categories 2..5 are kept");
    expect(w.spec.options.xaxis.categories.size() == 4 && w.spec.options.xaxis.categories[0] == "c",
           "category names follow");
    expect(w.spec.series[1].data[0] == 4, "data follows");
    ChartWindowedSpec y = apply_chart_window(spec, d, d.x, {2, 6}, false);
    expect(y.spec.options.yaxis.min && *y.spec.options.yaxis.min == 2.0 &&
               *y.spec.options.yaxis.max == 6.0,
           "a y window forces the axis");
    ChartWindowedSpec a = apply_chart_window(spec, d, {0, 2}, {0, 8}, true);
    expect(a.spec.options.yaxis.max && *a.spec.options.yaxis.max < 3.0,
           "auto scale fits the y axis to the window");
    ChartSpec st = bars();
    st.options.bar.stacked = true;
    expect(chart_domain(st).y.hi == 15.0, "a stacked domain sums the series");
    ChartSpec sc;
    sc.type = ChartType::Scatter;
    sc.series = {{"p", {}, {{1, 2}, {5, 9}, {3, 4}}}};
    const ChartDomain sd = chart_domain(sc);
    expect(sd.x == ChartWindow(1, 5) && sd.y == ChartWindow(2, 9), "scatter extents");
    ChartWindowedSpec sw = apply_chart_window(sc, sd, {2, 4}, {3, 5}, false);
    expect(*sw.spec.options.xaxis.min == 2.0 && *sw.spec.options.yaxis.max == 5.0,
           "scatter axes forced");
    expect(chart_domain(ChartSpec{}).x == ChartWindow(0, 1), "an empty spec has a unit domain");
}

} // namespace

int main() {
    zoom_keeps_the_anchor();
    zoom_types();
    clamps();
    pan_follows_the_drag();
    pinch_from_the_start_window();
    tween_instants();
    reduced_motion_and_disabled();
    domain_change();
    brush_model();
    brush_keyboard();
    windowing();
    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("chart_viewport: ok");
    return 0;
}
