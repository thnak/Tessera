// SPDX-License-Identifier: MIT
//
// Continuous-writer back-pressure (issue #1859, ADR-147 decision 5): a reusable policy over the
// lane's congestion state. Everything is deterministic - `ManualIoExecutor` and `ManualClock`
// drive the transitions, and a throwing body proves the fake lane's fault injection does not
// change the decision surface.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/io_backpressure.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>

namespace {

using tessera::runtime::IoBackPressureConfig;
using tessera::runtime::IoBackPressurePolicy;
using tessera::runtime::IoCongestion;
using tessera::runtime::IoLane;
using tessera::runtime::IoTask;
using tessera::runtime::IoWriteAction;
using tessera::runtime::ManualClock;
using tessera::runtime::ManualIoExecutor;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "io_backpressure: " << message << "\n";
    }
    return condition;
}

bool post_foreground(ManualIoExecutor& executor) {
    return executor.post(IoTask{[] {}, {}, IoLane::Interactive});
}

bool fill(ManualIoExecutor& executor, IoLane lane, std::size_t count) {
    bool ok = true;
    for (std::size_t index = 0; index < count; ++index) {
        ok = executor.post(IoTask{[] {}, {}, lane}) && ok;
    }
    return ok;
}

// Normal submits; every decision lands in exactly one counter, so no outcome is silent.
bool normal_posts_and_counts_every_outcome() {
    ManualClock clock(0.0);
    ManualIoExecutor executor(4, 4, &clock);
    IoBackPressurePolicy policy(executor);

    bool ok = expect(policy.congestion() == IoCongestion::Normal, "an empty lane is Normal");
    ok = expect(policy.consult(false, false, true) == IoWriteAction::Post,
                "a one-shot value posts on a Normal lane") &&
         ok;
    ok = expect(policy.stats().posted == 1 && policy.stats().total() == 1, "the post is counted") &&
         ok;

    // A second consult with nothing held is still a post: the policy does not invent queueing.
    ok = expect(policy.consult(false, false, false) == IoWriteAction::Post,
                "a second independent value posts too") &&
         ok;
    ok = expect(policy.stats().posted == 2 && policy.stats().total() == 2,
                "every outcome moved one counter") &&
         ok;
    return ok;
}

// At half the lane's bound, an idempotent value replaces the held one (latest-wins).
bool elevated_coalesces_idempotent_work() {
    ManualClock clock(0.0);
    ManualIoExecutor executor(4, 4, &clock);
    bool ok = expect(fill(executor, IoLane::Interactive, 2), "the lane fills to half its bound") &&
              expect(executor.health().interactive.congestion == IoCongestion::Elevated,
                     "half the bound is Elevated");
    IoBackPressurePolicy policy(executor, IoBackPressureConfig{IoLane::Interactive});

    ok = expect(policy.consult(true, false, true) == IoWriteAction::Coalesce,
                "a value beside an in-flight write coalesces") &&
         ok;
    ok = expect(policy.consult(false, true, true) == IoWriteAction::Coalesce,
                "a value beside a held value coalesces") &&
         ok;
    ok = expect(policy.consult(false, false, true) == IoWriteAction::Post,
                "with nothing held, an idempotent value still starts a write") &&
         ok;
    ok = expect(policy.stats().coalesced == 2 && policy.stats().posted == 1,
                "coalescing and posting are counted apart") &&
         ok;
    return ok;
}

// An ordered writer cannot replace an older held value; it waits, and the wait is counted.
bool elevated_defers_ordered_work_with_a_held_value() {
    ManualClock clock(0.0);
    ManualIoExecutor executor(4, 4, &clock);
    bool ok = expect(fill(executor, IoLane::Interactive, 2), "the lane is Elevated by count");
    IoBackPressurePolicy policy(executor, IoBackPressureConfig{IoLane::Interactive});

    ok = expect(policy.consult(false, true, false) == IoWriteAction::Defer,
                "ordered work with a held value defers") &&
         ok;
    ok = expect(policy.stats().deferred == 1 && policy.stats().rejected == 0,
                "the deferral is counted, not rejected silently") &&
         ok;
    // With no held value there is nothing to lose, so it posts.
    ok = expect(policy.consult(false, false, false) == IoWriteAction::Post,
                "ordered work with nothing held posts") &&
         ok;
    return ok;
}

// Saturated holds or refuses; both are counted, and a deferred value is released when the lane
// drains.
bool saturated_defers_then_releases() {
    ManualClock clock(0.0);
    ManualIoExecutor executor(4, 4, &clock);
    bool ok = expect(fill(executor, IoLane::Interactive, 4), "the lane fills to its bound") &&
              expect(executor.health().interactive.congestion == IoCongestion::Saturated,
                     "the bound is Saturated");
    IoBackPressurePolicy policy(executor, IoBackPressureConfig{IoLane::Interactive});

    ok = expect(policy.consult(true, true, true) == IoWriteAction::Defer,
                "a saturated idempotent writer holds its newest value") &&
         ok;
    ok = expect(policy.stats().deferred == 1, "the deferral is counted") && ok;

    for (int index = 0; index < 4; ++index) {
        ok = expect(executor.run_one(), "the lane drains one task") && ok;
    }
    ok = expect(policy.congestion() == IoCongestion::Normal, "the drained lane is Normal") && ok;
    ok = expect(policy.consult(false, true, true) == IoWriteAction::Post,
                "the held value posts once the lane recovers") &&
         ok;
    ok = expect(policy.stats().released == 1 && policy.stats().posted == 1,
                "the release is counted") &&
         ok;
    return ok;
}

// A lane that stays saturated cannot hold a value forever: the cap turns later decisions into a
// counted refusal.
bool saturated_deferral_cap_refuses() {
    ManualClock clock(0.0);
    ManualIoExecutor executor(4, 4, &clock);
    bool ok = expect(fill(executor, IoLane::Interactive, 4), "the lane is saturated");
    IoBackPressureConfig config;
    config.lane = IoLane::Interactive;
    config.max_consecutive_deferrals = 2;
    IoBackPressurePolicy policy(executor, config);

    ok = expect(policy.consult(true, true, true) == IoWriteAction::Defer, "first deferral") && ok;
    ok = expect(policy.consult(true, true, true) == IoWriteAction::Defer, "second deferral") && ok;
    ok = expect(policy.consult(true, true, true) == IoWriteAction::Reject,
                "the third decision refuses") &&
         ok;
    ok = expect(policy.stats().deferred == 2 && policy.stats().rejected == 1,
                "both outcomes are counted") &&
         ok;
    return ok;
}

// A caller may prefer to refuse immediately instead of holding work.
bool saturated_can_reject_immediately() {
    ManualClock clock(0.0);
    ManualIoExecutor executor(4, 4, &clock);
    bool ok = expect(fill(executor, IoLane::Interactive, 4), "the lane is saturated");
    IoBackPressureConfig config;
    config.lane = IoLane::Interactive;
    config.defer_when_saturated = false;
    IoBackPressurePolicy policy(executor, config);

    ok = expect(policy.consult(true, false, true) == IoWriteAction::Reject,
                "the configured reject wins") &&
         ok;
    ok = expect(policy.stats().rejected == 1 && policy.stats().deferred == 0,
                "the refusal is counted") &&
         ok;
    return ok;
}

// Age alone moves a lane (the ManualClock proof), and the policy follows it.
bool age_moves_the_decision() {
    ManualClock clock(0.0);
    ManualIoExecutor executor(4, 4, &clock);
    bool ok = expect(post_foreground(executor), "one interactive task is admitted");
    IoBackPressurePolicy policy(executor, IoBackPressureConfig{IoLane::Interactive});

    ok = expect(policy.congestion() == IoCongestion::Normal, "a fresh task is Normal") && ok;
    ok = expect(policy.consult(false, true, true) == IoWriteAction::Post,
                "Normal posts a held value") &&
         ok;
    clock.advance(1.0);
    ok = expect(policy.congestion() == IoCongestion::Elevated, "one second is Elevated") && ok;
    ok = expect(policy.consult(true, true, true) == IoWriteAction::Coalesce,
                "Elevated coalesces an idempotent value") &&
         ok;
    clock.advance(4.0);
    ok = expect(policy.congestion() == IoCongestion::Saturated, "five seconds is Saturated") && ok;
    ok = expect(policy.consult(true, true, true) == IoWriteAction::Defer,
                "Saturated holds the value") &&
         ok;
    return ok;
}

// The background lane's saturation never refuses an interactive writer's value.
bool lanes_are_independent() {
    ManualClock clock(0.0);
    ManualIoExecutor executor(4, 4, &clock);
    bool ok = expect(fill(executor, IoLane::Background, 4), "the background lane is saturated") &&
              expect(executor.health().background.congestion == IoCongestion::Saturated,
                     "and reports it");
    IoBackPressurePolicy frames(executor, IoBackPressureConfig{IoLane::Interactive});
    IoBackPressurePolicy writer(executor);
    ok = expect(frames.consult(true, true, true) == IoWriteAction::Post,
                "an interactive save still posts") &&
         ok;
    ok = expect(writer.consult(true, true, true) == IoWriteAction::Defer,
                "the background writer defers") &&
         ok;
    return ok;
}

// A fault-injected body (the fake lane's throwing task) is counted by the executor and changes no
// decision: congestion is about the lane, not the last task's result.
bool a_faulted_body_does_not_change_the_decision() {
    ManualClock clock(0.0);
    ManualIoExecutor executor(4, 4, &clock);
    IoBackPressurePolicy policy(executor, IoBackPressureConfig{IoLane::Interactive});
    bool ok = expect(executor.post(IoTask{[] { throw 1; }, {}, IoLane::Interactive}),
                     "the fault-injecting body is admitted") &&
              expect(policy.consult(false, false, true) == IoWriteAction::Post,
                     "the decision before the fault is Post");
    ok = expect(executor.run_one(), "the body runs") && ok;
    ok = expect(executor.stats().failed == 1, "the executor counted the fault") && ok;
    ok = expect(policy.consult(false, false, true) == IoWriteAction::Post,
                "the next decision is unaffected") &&
         ok;
    return ok;
}

// The action names are the diagnostic vocabulary (`io_write_action_name`).
bool action_names_are_readable() {
    return expect(tessera::runtime::io_write_action_name(IoWriteAction::Post) == "post" &&
                      tessera::runtime::io_write_action_name(IoWriteAction::Coalesce) ==
                          "coalesce" &&
                      tessera::runtime::io_write_action_name(IoWriteAction::Defer) == "defer" &&
                      tessera::runtime::io_write_action_name(IoWriteAction::Reject) == "reject",
                  "every action has a name");
}

} // namespace

int main() {
    bool ok = true;
    ok = normal_posts_and_counts_every_outcome() && ok;
    ok = elevated_coalesces_idempotent_work() && ok;
    ok = elevated_defers_ordered_work_with_a_held_value() && ok;
    ok = saturated_defers_then_releases() && ok;
    ok = saturated_deferral_cap_refuses() && ok;
    ok = saturated_can_reject_immediately() && ok;
    ok = age_moves_the_decision() && ok;
    ok = lanes_are_independent() && ok;
    ok = a_faulted_body_does_not_change_the_decision() && ok;
    ok = action_names_are_readable() && ok;
    if (ok) {
        tessera::testing::out() << "io_backpressure: ok\n";
        return 0;
    }
    return 1;
}
