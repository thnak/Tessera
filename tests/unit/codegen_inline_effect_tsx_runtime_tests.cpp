// SPDX-License-Identifier: MIT
//
// Inline `useEffect` cleanup and ordering from TSX, end to end (#1235, ADR-104). `Tracker.g.hpp`
// is generated at build time by `codegen_inline_effect_tsx_emit` from a component whose effect has
// a service-call body, a `setTimeout` setter and an inline `return () => ...` cleanup with no
// `bind::` region. The test drives it on a `ManualClock`/`TimerQueue` and records every service
// call: the cleanup runs once before the next effect on a dependency change and once on unmount in
// reverse time order, and nothing sets state after unmount.

#include "Tracker.hpp"
#include "demo/recorder.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string joined(const std::vector<std::string>& events) {
    std::string out;
    for (const std::string& event : events) {
        out += (out.empty() ? "" : ",") + event;
    }
    return out;
}

struct Rig {
    tessera::runtime::ManualClock clock{0.0};
    tessera::runtime::TimerQueue queue{8};
    tessera::appfw::TimerHost host{clock, queue};
    demo::RecorderImpl recorder;
    tessera::appfw::ServiceContext services;

    Rig() {
        check(services.provide<demo::Recorder>(recorder).has_value(),
              "the Recorder service is provided");
        check(services.provide<tessera::appfw::TimerHost>(host).has_value(),
              "the TimerHost is provided");
        check(services.freeze().has_value(), "the registry freezes");
    }

    // One loop tick: the clock moves and the due timers fire.
    void advance(double seconds) {
        clock.advance(seconds);
        queue.fire_due(clock.now_seconds());
    }
};

// The inline effect and its cleanup need no `bind::` region; mount, a dependency change through
// the timer's setter, and unmount run the calls in order.
void test_inline_effect_cleanup_order() {
    Rig rig;
    demo::Tracker tracker;
    tessera::ui::Node root(900);
    tracker.build(root);
    check(tracker.required_services().size() == 2,
          "the component requires the Recorder and TimerHost");
    tracker.mount(rig.services);
    check(joined(rig.recorder.events()) == "enter:a",
          "mount runs the inline effect body once: " + joined(rig.recorder.events()));
    check(rig.queue.size() == 1, "the effect's one-shot timer is armed");
    check(tracker.label() == "a", "the label starts at the initial value");

    rig.advance(0.05);
    check(rig.queue.size() == 1, "the timer holds before its deadline");
    check(tracker.label() == "a", "no setter runs before the timer fires");

    rig.advance(0.05);
    check(rig.queue.size() == 1, "the one-shot fired: the refreshed effect armed a new timer");
    check(tracker.label() == "b", "the timer callback set the state");
    check(joined(rig.recorder.events()) == "enter:a,leave:cleanup,enter:b",
          "the cleanup runs before the refreshed effect on a dependency change: " +
              joined(rig.recorder.events()));

    tracker.update();
    check(joined(rig.recorder.events()) == "enter:a,leave:cleanup,enter:b",
          "an unchanged dependency runs neither cleanup nor effect again");
    check(rig.queue.size() == 1, "and leaves the armed timer in place");

    tracker.unmount();
    check(joined(rig.recorder.events()) == "enter:a,leave:cleanup,enter:b,leave:cleanup",
          "unmount runs the cleanup once: " + joined(rig.recorder.events()));
    check(rig.queue.size() == 0, "unmount cancelled the effect's timer");
    rig.advance(10.0);
    check(joined(rig.recorder.events()) == "enter:a,leave:cleanup,enter:b,leave:cleanup",
          "no effect or cleanup runs after unmount");
    check(rig.queue.size() == 0 && tracker.label() == "b",
          "no timer fires and no setter runs after unmount");
}

// Unmounting before the timer's setter fires cancels the owned timer: the effect body's setter
// never runs after unmount, only the cleanup does.
void test_unmount_before_setter() {
    Rig rig;
    demo::Tracker tracker;
    tessera::ui::Node root(900);
    tracker.build(root);
    tracker.mount(rig.services);
    check(joined(rig.recorder.events()) == "enter:a", "mount ran the effect body");
    tracker.unmount();
    check(joined(rig.recorder.events()) == "enter:a,leave:cleanup",
          "unmount ran only the inline cleanup");
    check(rig.queue.size() == 0, "the pending setter timer was cancelled");
    rig.advance(5.0);
    check(tracker.label() == "a", "the cancelled timer never called its setter");
    check(joined(rig.recorder.events()) == "enter:a,leave:cleanup", "nothing ran after unmount");
}

} // namespace

int main() {
    test_inline_effect_cleanup_order();
    test_unmount_before_setter();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen inline effect tsx runtime tests passed\n";
    return 0;
}
