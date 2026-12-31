// SPDX-License-Identifier: MIT

// `AsyncEffectHost` (ADR-104 decision 2, issue #1524): an effect run is a task under the lent
// `TaskScope`, ended by its slot's token. The coroutine here is shaped exactly like the one the
// generated component emits (a step, `co_await delay`, a step), so what is proved is what the
// generated code relies on: nothing runs inline, a cancelled run never reaches its next step, a new
// `begin()` ends the previous run, and a closing scope ends every run. A `ManualClock` makes every
// deadline exact; nothing reads a wall clock and nothing blocks.

#include "tessera/appfw/async_effect_host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/task_time.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"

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

using tessera::appfw::AsyncEffectHost;
using tessera::appfw::AsyncEffectSlot;
using tessera::appfw::TaskScope;
using tessera::appfw::TaskScopeConfig;
using tessera::runtime::CompletionQueue;
using tessera::runtime::ManualClock;
using tessera::runtime::Task;
using tessera::runtime::TaskContext;
using tessera::runtime::TimerQueue;

// What an effect body does between its awaits is a setter; here it is a counter.
Task<void> two_step_body(TaskContext context, int& stage, double seconds) {
    stage = 1;
    const auto slept = co_await tessera::runtime::delay(context, seconds);
    if (!slept) {
        co_return;
    }
    stage = 2;
    const auto again = co_await tessera::runtime::delay(context, seconds);
    if (!again) {
        co_return;
    }
    stage = 3;
}

struct Rig {
    ManualClock clock{0.0};
    TimerQueue timers{64}; // above kParkedCompletions, for the bound test
    CompletionQueue completions{64};
    TaskScope scope;
    AsyncEffectHost host;

    explicit Rig(TaskScopeConfig config = {})
        : scope(clock, completions, config),
          host(scope, clock, timers, completions) {}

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
    bool start(AsyncEffectSlot& slot, int& stage, double seconds = 0.5) {
        return host.spawn(two_step_body(host.begin(slot), stage, seconds));
    }
};

void test_a_run_proceeds_in_steps_on_the_clock() {
    Rig rig;
    AsyncEffectSlot slot;
    int stage = 0;
    check(rig.start(slot, stage), "the run spawns");
    check(stage == 0, "nothing runs inline: the first step is posted to the queue");
    rig.pump();
    check(stage == 1, "the first step runs when the queue drains");
    rig.advance(0.4);
    check(stage == 1, "the sleep holds until its deadline");
    rig.advance(0.1);
    check(stage == 2, "the second step runs at the deadline");
    rig.advance(0.5);
    check(stage == 3, "and the third at the next");
    check(rig.scope.live() == 0 && rig.scope.finished() == 1, "the scope retired the run");
    check(rig.timers.size() == 0, "no timer stays scheduled, so an idle app parks");
}

void test_cancel_before_the_next_step_runs_nothing_more() {
    Rig rig;
    AsyncEffectSlot slot;
    int stage = 0;
    check(rig.start(slot, stage), "spawns");
    rig.pump();
    rig.advance(0.3);
    rig.host.cancel(slot);
    rig.advance(5.0);
    check(stage == 1, "a cancelled run never reaches its next setter (stale-result guard)");
    check(rig.scope.live() == 0, "the cancelled run wound down");
    check(rig.scope.cancelled_children() == 1, "the scope counts it as a cancellation");
    check(rig.timers.size() == 0, "its sleep timer is gone");
    rig.host.cancel(slot);
    check(!slot.started, "cancel is idempotent");
}

void test_cancel_before_the_first_step() {
    Rig rig;
    AsyncEffectSlot slot;
    int stage = 0;
    check(rig.start(slot, stage), "spawns");
    rig.host.cancel(slot);
    rig.advance(5.0);
    check(stage == 0, "a run cancelled before its first resume never starts");
    check(rig.scope.live() == 0, "and leaves nothing live");
}

void test_begin_ends_the_previous_run() {
    Rig rig;
    AsyncEffectSlot slot;
    int first = 0;
    int second = 0;
    check(rig.start(slot, first), "the first run spawns");
    rig.pump();
    rig.advance(0.3);
    check(rig.start(slot, second), "a dependency change starts the next run on the same slot");
    rig.pump();
    rig.advance(0.5);
    check(first == 1, "the previous run did not advance");
    check(second == 2, "the new run proceeds from its own start");
    rig.advance(0.5);
    check(second == 3 && first == 1, "only the new run completes");
}

void test_a_slot_does_not_cancel_its_neighbours() {
    Rig rig;
    AsyncEffectSlot a;
    AsyncEffectSlot b;
    int a_stage = 0;
    int b_stage = 0;
    check(rig.start(a, a_stage) && rig.start(b, b_stage), "two effects spawn");
    rig.pump();
    rig.host.cancel(a);
    rig.advance(0.5);
    check(a_stage == 1, "the cancelled effect stopped");
    check(b_stage == 2, "its neighbour carried on");
    // A scope must be drained before it is destroyed: a task still suspended at its next await owns
    // a coroutine frame only the scope's wind-down can release, and LeakSanitizer reports it when
    // the rig goes away first (issue #1560).
    rig.scope.close(rig.clock.now_seconds() + 1.0);
    rig.advance(5.0);
    check(rig.scope.drained(), "the scope drained before it went away");
}

void test_closing_the_scope_ends_every_run() {
    Rig rig;
    AsyncEffectSlot a;
    AsyncEffectSlot b;
    int a_stage = 0;
    int b_stage = 0;
    check(rig.start(a, a_stage) && rig.start(b, b_stage), "two effects spawn");
    rig.pump();
    rig.scope.close(rig.clock.now_seconds() + 1.0);
    rig.advance(5.0);
    check(a_stage == 1 && b_stage == 1, "a closing scope cancelled both runs");
    check(rig.scope.drained(), "and drained");
    int late = 0;
    check(!rig.start(a, late), "a closed scope refuses a new run");
    check(rig.host.refused() == 1, "the refusal is counted");
}

void test_a_full_scope_refuses_and_nothing_runs_detached() {
    TaskScopeConfig config;
    config.capacity = 1;
    Rig rig(config);
    AsyncEffectSlot a;
    AsyncEffectSlot b;
    int a_stage = 0;
    int b_stage = 0;
    check(rig.start(a, a_stage), "the first run fits");
    check(!rig.start(b, b_stage), "the second is refused: the scope is bounded");
    rig.pump();
    rig.advance(0.5);
    rig.advance(0.5);
    check(a_stage == 3, "the admitted run completes");
    check(b_stage == 0, "the refused run never ran");
    check(rig.host.started() == 1 && rig.host.refused() == 1, "both outcomes are counted");
}

void test_invalid_sleep_ends_the_run_quietly() {
    Rig rig;
    AsyncEffectSlot slot;
    int stage = 0;
    check(rig.start(slot, stage, -1.0), "spawns");
    rig.advance(1.0);
    check(stage == 1, "a sleep the clock cannot honour stops the run at that step");
    check(rig.scope.failed() == 0, "it is not a failure");
}

struct FailureProbe {
    int calls = 0;
    std::string effect;
    std::string message;
};

void capture_failure(void* context, std::string_view effect, std::string_view message) {
    auto* probe = static_cast<FailureProbe*>(context);
    ++probe->calls;
    probe->effect.assign(effect);
    probe->message.assign(message);
}

void test_uncaught_failure_is_counted_and_kept_bounded() {
    Rig rig;
    const std::string long_text(600, 'x');
    rig.host.report_failure("demo::Load", long_text);
    check(rig.host.failures() == 1, "the host counted the failure");
    check(rig.host.last_failure().size() == 256, "the last failure text is bounded to 256 bytes");
    check(rig.scope.failed() == 0, "a reported failure is not a scope exception");

    FailureProbe probe;
    rig.host.set_failure_sink(&capture_failure, &probe);
    rig.host.report_failure("demo::Save", "network down");
    check(probe.calls == 1 && probe.effect == "demo::Save" && probe.message == "network down",
          "the installed sink receives the effect and message");
    check(rig.host.failures() == 2, "the failure counter still increments");
}

// A run shaped like a generated one: a step, then the gate, then the setter.
Task<void> gated_body(TaskContext context, AsyncEffectHost& host, std::vector<int>& order, int id) {
    const auto slept = co_await tessera::runtime::delay(context, 0.5);
    if (!slept) {
        co_return;
    }
    if (!co_await host.deliver()) {
        order.push_back(-id);
        co_return;
    }
    order.push_back(id);
}

void test_a_suspended_app_holds_runs_and_delivers_in_order() {
    Rig rig;
    AsyncEffectSlot first;
    AsyncEffectSlot second;
    AsyncEffectSlot gone;
    std::vector<int> order;
    check(rig.host.spawn(gated_body(rig.host.begin(first), rig.host, order, 1)), "spawned");
    check(rig.host.spawn(gated_body(rig.host.begin(second), rig.host, order, 2)), "spawned");
    check(rig.host.spawn(gated_body(rig.host.begin(gone), rig.host, order, 3)), "spawned");
    rig.pump();
    rig.host.set_suspended(true);
    rig.advance(1.0);
    check(order.empty() && rig.host.parked() == 3, "no run goes on while suspended");
    rig.host.cancel(gone);
    rig.pump();
    check(rig.host.parked() == 2, "a cancelled run stops waiting");
    rig.host.set_suspended(false);
    check(order.empty(), "waking only posts the runs");
    rig.pump();
    check(order == std::vector<int>{1, 2}, "they go on in the order their steps completed");
    check(rig.host.parked_dropped() == 0 && rig.scope.live() == 0, "nothing is left");
}

void test_the_wait_list_is_bounded() {
    constexpr int kRuns = static_cast<int>(tessera::appfw::kParkedCompletions) + 2;
    Rig rig{TaskScopeConfig{kRuns}};
    std::vector<AsyncEffectSlot> slots(static_cast<std::size_t>(kRuns));
    std::vector<int> order;
    for (int i = 0; i < kRuns; ++i) {
        AsyncEffectSlot& slot = slots[static_cast<std::size_t>(i)];
        check(rig.host.spawn(gated_body(rig.host.begin(slot), rig.host, order, i + 1)), "spawned");
    }
    rig.pump();
    rig.host.set_suspended(true);
    rig.advance(1.0);
    check(rig.host.parked() == tessera::appfw::kParkedCompletions, "at most 32 runs wait");
    check(rig.host.parked_dropped() == 2, "the drops are counted");
    check(order == std::vector<int>{-1, -2}, "the oldest are dropped and told so");
    rig.host.set_suspended(false);
    rig.pump();
    check(order.size() == static_cast<std::size_t>(kRuns) && order[2] == 3 && order.back() == kRuns,
          "the rest go on, oldest first");
    check(rig.scope.live() == 0, "nothing is left");
}

} // namespace

int main() {
    test_a_suspended_app_holds_runs_and_delivers_in_order();
    test_the_wait_list_is_bounded();
    test_a_run_proceeds_in_steps_on_the_clock();
    test_cancel_before_the_next_step_runs_nothing_more();
    test_cancel_before_the_first_step();
    test_begin_ends_the_previous_run();
    test_a_slot_does_not_cancel_its_neighbours();
    test_closing_the_scope_ends_every_run();
    test_a_full_scope_refuses_and_nothing_runs_detached();
    test_invalid_sleep_ends_the_run_quietly();
    test_uncaught_failure_is_counted_and_kept_bounded();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "async effect host tests passed\n";
    return 0;
}
