// SPDX-License-Identifier: MIT
//
// Async effects from TSX, end to end (ADR-104 decision 2, issue #1524). `Sequence.g.hpp` is
// generated at build time from a component whose effect is `useAsyncEffect(async () => { ... await
// sleep(pause) ... })` (codegen_async_tsx_emit); this test mounts it against an `AsyncEffectHost`
// over a `TaskScope`, a `ManualClock` and a `TimerQueue`, and checks what the TSX promised: nothing
// runs inline, the sleeps run on the injected clock, a changed dependency replaces the run (the old
// run never reaches its next setter), unmount cancels it, and nothing stays scheduled afterwards.

#include "Sequence.hpp"
#include "tessera/appfw/async_effect_host.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/task_scope.hpp"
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
    tessera::runtime::TimerQueue timers{8};
    tessera::runtime::CompletionQueue completions{64};
    tessera::appfw::TaskScope scope{clock, completions};
    tessera::appfw::AsyncEffectHost host{scope, clock, timers, completions};
    tessera::appfw::ServiceContext services;

    Rig() {
        check(services.provide<tessera::appfw::AsyncEffectHost>(host).has_value(),
              "the host is provided");
        check(services.freeze().has_value(), "the registry freezes");
    }

    void pump() {
        while (!completions.empty()) {
            completions.run(1);
        }
    }
    // One loop tick: the clock moves, due timers fire, the queued resumes run.
    void advance(double seconds) {
        clock.advance(seconds);
        timers.fire_due(clock.now_seconds());
        pump();
    }
};

void test_requirement_is_declared() {
    const auto required = demo::Sequence::required_services();
    check(required.size() == 1 && required[0].id == tessera::appfw::AsyncEffectHost::kServiceId,
          "the component requires the AsyncEffectHost");
    check(required[0].type == "tessera::appfw::AsyncEffectHost", "and names its type");
}

void test_the_sequence_runs_on_the_injected_clock() {
    Rig rig;
    demo::Sequence sequence;
    tessera::ui::Node root(900);
    sequence.build(root);
    sequence.mount(rig.services);
    check(sequence.stage() == 0, "mounting runs nothing inline");
    rig.pump();
    check(sequence.stage() == 1, "the first step runs when the queue drains");
    rig.advance(0.4);
    check(sequence.stage() == 1, "the sleep holds until its deadline");
    rig.advance(0.1);
    check(sequence.stage() == 2, "the second step runs at the deadline");
    rig.advance(0.5);
    check(sequence.stage() == 3, "and the third at the next");
    check(rig.scope.live() == 0, "the run retired");
    check(rig.timers.size() == 0, "no timer stays scheduled, so an idle app parks");
    sequence.unmount();
}

void test_a_changed_dependency_replaces_the_run() {
    Rig rig;
    demo::Sequence sequence;
    tessera::ui::Node root(900);
    sequence.build(root);
    sequence.mount(rig.services);
    rig.pump();
    rig.advance(0.3);
    check(sequence.stage() == 1, "the first run is mid-sleep");

    tessera::ui::Event click;
    click.type = tessera::ui::EventType::Click;
    check(!root.children().empty() && root.children()[0]->run_event_bindings(click) == 1,
          "the View has the generated click binding");
    sequence.update();
    rig.pump();
    check(sequence.stage() == 1, "the new run started from its first step");

    // The old run would reach its second step at 0.5 s; the new one sleeps 1.0 s from the update.
    rig.advance(0.7);
    check(sequence.stage() == 1, "the replaced run never reached its next setter");
    rig.advance(0.3);
    check(sequence.stage() == 2, "the new run proceeds on its own deadline");
    rig.advance(1.0);
    check(sequence.stage() == 3, "and completes");
    check(rig.scope.cancelled_children() == 1, "the scope saw exactly one cancelled run");
    sequence.update();
    rig.pump();
    check(rig.host.started() == 2, "an update with unchanged dependencies starts no new run");
    sequence.unmount();
}

void test_unmount_cancels_the_run() {
    Rig rig;
    demo::Sequence sequence;
    tessera::ui::Node root(900);
    sequence.build(root);
    sequence.mount(rig.services);
    rig.pump();
    sequence.unmount();
    rig.advance(10.0);
    check(sequence.stage() == 1, "no step runs after unmount");
    check(rig.scope.live() == 0 && rig.timers.size() == 0, "nothing is left live or scheduled");
}

void test_unmount_before_the_first_step() {
    Rig rig;
    demo::Sequence sequence;
    tessera::ui::Node root(900);
    sequence.build(root);
    sequence.mount(rig.services);
    sequence.unmount();
    rig.advance(5.0);
    check(sequence.stage() == 0, "a run cancelled before its first resume never starts");
}

} // namespace

int main() {
    test_requirement_is_declared();
    test_the_sequence_runs_on_the_injected_clock();
    test_a_changed_dependency_replaces_the_run();
    test_unmount_cancels_the_run();
    test_unmount_before_the_first_step();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen async tsx runtime tests passed\n";
    return 0;
}
