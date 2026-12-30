// SPDX-License-Identifier: MIT
//
// The scrollbar hold as a timer wake source (issue #1404, docs/specs/interaction-defaults-v1.md
// section 7.4): with a `TimerQueue` on the loop, a thumb in its 800 ms hold lets the loop park and
// wakes it once at the end of the hold, so only the 150 ms fade ticks frames. Deterministic: a
// ManualClock, scripted wheel input, a counting paint sink.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstddef>
#include <memory>
#include <utility>

namespace {

using tessera::ui::Node;

constexpr double kStep = 1.0 / 60.0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_host_scroll_timer: " << message << "\n";
    }
    return condition;
}

class NullSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
};

struct Harness {
    tessera::runtime::ManualClock clock;
    tessera::runtime::TimerQueue timers;
    tessera::runtime::RuntimeLoop loop;
    tessera::app::AppHost host;
    std::size_t rendered = 0;
    double last_frame = 0.0;

    Harness(Node& root, tessera::ui::style::CompiledStyleSheet sheet)
        : loop(clock, config(timers)),
          host(root, std::move(sheet), loop, host_config()) {}

    static tessera::runtime::RuntimeLoopConfig config(tessera::runtime::TimerQueue& timers) {
        tessera::runtime::RuntimeLoopConfig cfg;
        cfg.render_on_demand = true;
        cfg.timers = &timers;
        return cfg;
    }
    static tessera::app::HostConfig host_config() {
        tessera::app::HostConfig cfg;
        cfg.width = 320.0f;
        cfg.height = 240.0f;
        return cfg;
    }

    // One loop iteration the way a window driver runs it: advance time, tick, and run a frame
    // only when the loop asks for one. Returns whether a frame ran.
    bool step() {
        clock.advance(kStep);
        const tessera::runtime::RuntimeTick tick = loop.tick();
        if (!tick.should_render) {
            return false;
        }
        // The driver passes the real time since its last frame, which spans a whole parked hold.
        const double now = clock.now_seconds();
        const double dt = now - last_frame;
        last_frame = now;
        const tessera::app::HostFrame frame = host.begin_frame(dt, tick.alpha);
        NullSink sink;
        if (frame.frame_due) {
            (void)host.paint(sink);
        }
        host.end_frame();
        // The window driver clears the loop's render request after every frame it ran, so a wake
        // that changed nothing cannot latch into a phantom request.
        loop.clear_render_dirty();
        rendered += frame.frame_due ? 1 : 0;
        return frame.frame_due;
    }
};

} // namespace

int main() {
    Node root(1);
    root.set_element_kind("View");
    root.set_inline_style_text("width", "100%");
    root.set_inline_style_text("height", "100%");
    auto scroll = std::make_unique<Node>(2);
    scroll->set_element_kind("Scroll");
    scroll->set_inline_style_text("width", "100px");
    scroll->set_inline_style_text("height", "200px");
    auto tall = std::make_unique<Node>(3);
    tall->set_element_kind("View");
    tall->set_inline_style_text("width", "100px");
    tall->set_inline_style_text("height", "1000px");
    scroll->add_child(std::move(tall));
    Node& scroller = root.add_child(std::move(scroll));
    scroller.set_scrollable_y(true);

    Harness h(root, tessera::ui::style::compile_stylesheet(""));
    tessera::ui::InputRouter router;
    h.host.attach_input_router(router);

    h.loop.request_frame();
    for (int i = 0; i < 4; ++i) {
        h.loop.request_frame();
        (void)h.step();
    }
    // Settled: the loop parks.
    std::size_t idle_frames = 0;
    for (int i = 0; i < 30; ++i) {
        idle_frames += h.step() ? 1 : 0;
    }
    if (!expect(idle_frames == 0, "an idle scene runs no frames")) {
        return 1;
    }

    tessera::ui::InputEvent wheel;
    wheel.type = tessera::ui::InputEventType::Wheel;
    wheel.x = 10.0f;
    wheel.y = 10.0f;
    wheel.dy = 1.0f;
    (void)router.dispatch(root, wheel);
    h.loop.request_frame();

    // The move: a frame per tick until it lands.
    std::size_t move_frames = 0;
    while (scroller.scroll_animation_active() && move_frames < 60) {
        move_frames += h.step() ? 1 : 0;
    }
    if (!expect(move_frames > 1 && move_frames <= 25, "the move ticks frames until it lands") ||
        !expect(scroller.scrollbar_alpha() == 1.0f, "the thumb is shown at the end of the move")) {
        return 2;
    }
    // Let the frame that closes the move run, without forcing more afterwards.
    for (int i = 0; i < 3; ++i) {
        (void)h.step();
    }

    // The hold: the loop parks (no frames) and a timer is pending for the end of the hold.
    const std::size_t before_hold = h.rendered;
    double parked = 0.0;
    while (scroller.scrollbar_alpha() == 1.0f && parked < 2.0) {
        (void)h.step();
        parked += kStep;
        if (h.timers.size() == 0 && scroller.scrollbar_alpha() == 1.0f && parked < 0.3) {
            tessera::testing::err() << "app_host_scroll_timer: no hold timer is pending\n";
            return 3;
        }
    }
    const std::size_t hold_frames = h.rendered - before_hold;
    if (!expect(scroller.scrollbar_alpha() < 1.0f, "the thumb starts fading after the hold") ||
        !expect(parked > 0.6 && parked < 1.0, "the fade starts near the end of the 800 ms hold") ||
        !expect(hold_frames <= 3, "the hold itself costs no per-tick frames")) {
        return 4;
    }

    // The fade ticks, then the loop returns to zero frames and no timer is left.
    std::size_t fade_frames = 0;
    for (int i = 0; i < 40; ++i) {
        fade_frames += h.step() ? 1 : 0;
    }
    if (!expect(scroller.scrollbar_alpha() == 0.0f, "the thumb ends hidden") ||
        !expect(fade_frames >= 5 && fade_frames <= 15, "only the fade ticks frames")) {
        return 5;
    }
    std::size_t after = 0;
    for (int i = 0; i < 120; ++i) {
        after += h.step() ? 1 : 0;
    }
    if (!expect(after == 0, "after the fade the loop parks again") ||
        !expect(h.timers.size() == 0, "and no timer is left")) {
        return 6;
    }

    // A fling and the edge spring it hands off to tick frames, then the loop parks again. The fling
    // is started the way a release does, with no input event: the activity epoch alone wakes the
    // scroll walk.
    (void)tessera::ui::scroll_to(scroller, 0.0f, 600.0f);
    (void)tessera::ui::start_fling(scroller, 0.0f, 3000.0f);
    h.loop.request_frame();
    std::size_t fling_frames = 0;
    for (int i = 0; i < 200; ++i) {
        fling_frames += h.step() ? 1 : 0;
    }
    if (!expect(scroller.scroll_y() > 790.0f, "the fling carries the offset to the end") ||
        !expect(fling_frames >= 10, "a fling ticks frames") ||
        !expect(scroller.scroll_motion().at_rest(), "the spring settles")) {
        return 7;
    }
    std::size_t fade_after_fling = 0;
    for (int i = 0; i < 200; ++i) {
        fade_after_fling += h.step() ? 1 : 0;
    }
    if (!expect(fade_after_fling <= 14,
                "after the fling only the thumb's fade remains, then the loop parks")) {
        return 8;
    }
    std::size_t quiet = 0;
    for (int i = 0; i < 120; ++i) {
        quiet += h.step() ? 1 : 0;
    }
    if (!expect(quiet == 0, "and then nothing ticks")) {
        return 9;
    }
    // Frames that other work forces during a hold skip the scroll walk but still count their time:
    // the fade starts at the end of the same 800 ms hold, not later by the frames that were
    // skipped.
    (void)tessera::ui::scroll_to(scroller, 0.0f, 0.0f);
    (void)router.dispatch(root, wheel);
    h.loop.request_frame();
    std::size_t busy_move = 0;
    while (scroller.scroll_animation_active() && busy_move < 60) {
        busy_move += h.step() ? 1 : 0;
    }
    for (int i = 0; i < 3; ++i) {
        (void)h.step();
    }
    double busy_hold = 0.0;
    while (scroller.scrollbar_alpha() == 1.0f && busy_hold < 2.0) {
        h.loop.request_frame();
        (void)h.step();
        busy_hold += kStep;
    }
    if (!expect(scroller.scrollbar_alpha() < 1.0f, "the thumb fades after a hold full of frames") ||
        !expect(busy_hold > 0.6 && busy_hold < 1.0,
                "skipped hold frames still count towards the 800 ms hold")) {
        return 10;
    }
    // A notch that lands while the loop is parked on the hold glides like any other: the parked
    // time belongs to the thumb's countdown, not to the move that just started.
    for (int i = 0; i < 200; ++i) {
        (void)h.step();
    }
    (void)tessera::ui::scroll_to(scroller, 0.0f, 0.0f);
    (void)router.dispatch(root, wheel);
    h.loop.request_frame();
    for (int i = 0; i < 40; ++i) {
        (void)h.step(); // the move lands, then the loop parks on the hold
    }
    const float rested = scroller.scroll_y();
    (void)router.dispatch(root, wheel);
    h.loop.request_frame();
    (void)h.step();
    if (!expect(scroller.scroll_y() > rested &&
                    scroller.scroll_y() < rested + tessera::ui::kPixelsPerWheelUnit / 2.0f,
                "the first frame of a notch during the hold is one step, not a jump") ||
        !expect(scroller.scroll_animation_active(), "and the move is still running")) {
        return 11;
    }
    tessera::testing::out() << "app_host_scroll_timer: ok\n";
    return 0;
}
