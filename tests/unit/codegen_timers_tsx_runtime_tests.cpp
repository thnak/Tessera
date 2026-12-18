// SPDX-License-Identifier: MIT
//
// Timers in a `useEffect` from TSX, end to end (ADR-104, issue #1526). `Ticker.g.hpp` is generated
// at build time from a component whose effects call `setInterval` and `setTimeout`
// (codegen_timers_tsx_emit); this test mounts it against a `TimerHost` on a `ManualClock` and
// checks what the TSX promised: the timers run on the injected clock, a changed dependency
// restarts them, the cleanup and unmount cancel them, and nothing stays scheduled for a static UI.

#include "KeepAlive.hpp"
#include "Ticker.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

struct Rig {
    tessera::runtime::ManualClock clock{0.0};
    tessera::runtime::TimerQueue queue{8};
    tessera::appfw::TimerHost host{clock, queue};
    tessera::appfw::ServiceContext services;

    Rig() {
        check(services.provide<tessera::appfw::TimerHost>(host).has_value(),
              "the host is provided");
        check(services.freeze().has_value(), "the registry freezes");
    }

    // One loop tick: the clock moves and the due timers fire.
    void advance(double seconds) {
        clock.advance(seconds);
        queue.fire_due(clock.now_seconds());
    }
};

void test_requirement_is_declared() {
    const auto required = demo::Ticker::required_services();
    check(required.size() == 1 && required[0].id == tessera::appfw::TimerHost::kServiceId,
          "the component requires the TimerHost");
    check(required[0].type == "tessera::appfw::TimerHost", "and names its type");
}

void test_timers_run_on_the_injected_clock() {
    Rig rig;
    demo::Ticker ticker;
    tessera::ui::Node root(900);
    ticker.build(root);
    ticker.mount(rig.services);
    check(rig.queue.size() == 2, "mounting armed the interval and the one-shot");
    check(ticker.ticks() == 0 && !ticker.done(), "nothing has run yet");

    rig.advance(1.0);
    check(ticker.ticks() == 1, "the interval ran its callback after one period");
    rig.advance(1.0);
    check(ticker.ticks() == 2, "and again");
    check(!ticker.done(), "the one-shot waits for its own delay");
    rig.advance(1.0);
    check(ticker.ticks() == 3 && ticker.done(), "at 3 s both ran");
    check(rig.queue.size() == 1, "the fired one-shot left the queue; the interval stays");

    ticker.unmount();
    check(rig.queue.size() == 0, "unmount cancelled the interval, so the loop can park");
    rig.advance(10.0);
    check(ticker.ticks() == 3, "no callback runs after unmount");
}

void test_a_changed_dependency_restarts_the_timer() {
    Rig rig;
    demo::Ticker ticker;
    tessera::ui::Node root(900);
    ticker.build(root);
    ticker.mount(rig.services);
    rig.advance(0.9);

    // The click sets `delay` to 500; the update after it re-runs the effect whose dependency it is.
    tessera::ui::Event click;
    click.type = tessera::ui::EventType::Click;
    check(!root.children().empty() && root.children()[0]->run_event_bindings(click) == 1,
          "the View has the generated click binding");
    ticker.update();
    check(rig.queue.size() == 2, "the old interval was cancelled and a new one armed");

    rig.advance(0.4);
    check(ticker.ticks() == 0, "the new period measures from the restart, not from mount");
    rig.advance(0.1);
    check(ticker.ticks() == 1, "the 500 ms interval fires");
    rig.advance(0.5);
    check(ticker.ticks() == 2, "and keeps its cadence");
    ticker.update();
    check(rig.queue.size() == 2, "an update with unchanged dependencies arms nothing new");
    ticker.unmount();
    check(rig.queue.size() == 0, "unmount cancels both");
}

// Surface pause (ADR-104 follow-up 4, #1526): a per-window TimerHost paused holds its generated
// timers and wakes nothing; resume fires the overdue interval once. A `keepAlive` call site
// ignores the pause, proving the option reached the generated arm call.
void test_surface_pause_holds_generated_timers() {
    Rig rig;
    demo::Ticker ticker;
    tessera::ui::Node root(900);
    ticker.build(root);
    ticker.mount(rig.services);
    rig.host.set_paused(true);
    rig.advance(1.0);
    check(ticker.ticks() == 0, "a paused surface holds the generated interval");
    check(rig.queue.size() == 2, "the paused timers stay armed");
    rig.host.set_paused(false);
    rig.advance(0.0);
    check(ticker.ticks() == 1, "the overdue generated interval fires once on resume");
    ticker.unmount();
    check(rig.queue.size() == 0, "unmount cancels both after resume");
}

void test_keep_alive_timer_ignores_surface_pause() {
    Rig rig;
    demo::KeepAlive alive;
    tessera::ui::Node root(900);
    alive.build(root);
    alive.mount(rig.services);
    check(rig.queue.size() == 1, "the keep-alive interval is armed");
    rig.host.set_paused(true);
    rig.advance(0.5);
    check(alive.pings() == 1, "a keepAlive timer fires while the surface is hidden");
    rig.advance(1.0);
    check(alive.pings() == 2, "missed periods coalesce to one fire while paused");
    rig.advance(0.5);
    check(alive.pings() == 3, "and the cadence resumes on the next period");
    alive.unmount();
    check(rig.queue.size() == 0, "unmount cancels the keep-alive timer");
}

void test_unmount_before_a_timer_fires() {
    Rig rig;
    demo::Ticker ticker;
    tessera::ui::Node root(900);
    ticker.build(root);
    ticker.mount(rig.services);
    ticker.unmount();
    check(rig.queue.size() == 0, "an immediate unmount leaves nothing scheduled");
    rig.advance(5.0);
    check(ticker.ticks() == 0 && !ticker.done(), "so nothing ever ran");
}

} // namespace

int main() {
    test_requirement_is_declared();
    test_timers_run_on_the_injected_clock();
    test_a_changed_dependency_restarts_the_timer();
    test_surface_pause_holds_generated_timers();
    test_keep_alive_timer_ignores_surface_pause();
    test_unmount_before_a_timer_fires();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen timers tsx runtime tests passed\n";
    return 0;
}
