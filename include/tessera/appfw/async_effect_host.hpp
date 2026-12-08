// SPDX-License-Identifier: MIT
//
// `AsyncEffectHost`: the structured-cancellation owner of the `useAsyncEffect` bodies a compiled
// component runs (ADR-104 decision 2, issue #1524). It is a service the component requires
// (ADR-050 section 3.1), so the composition root provides one and startup validation names a
// component whose host is missing.
//
// What it owns, and why:
//
//   * no tasks of its own: a run is a `runtime::Task<void>` spawned into the `TaskScope` the root
//     lends it, so the scope's bounds (a full scope refuses, no detached work) and its shutdown
//     (`close()` cancels every child) apply to effect work unchanged;
//   * one `AsyncEffectSlot` per effect, held by the component. `begin()` cancels the run the slot
//     started before and hands the next run a fresh token linked to the scope's, so a dependency
//     change, a cleanup and unmount all end the previous run the same way: the task checks its
//     token before every resume, so a cancelled run never reaches its next setter. The stale-result
//     guard is structural, there is no `cancelled` flag for generated code to forget;
//   * the time seams (`Clock`, `TimerQueue`) in each run's `TaskContext`, which is how
//     `await sleep(ms)` (`runtime::delay`) shares the timers' clock and pause.
//
// Deviation from the ADR text, stated plainly: the scope is the root's (window or app), not one per
// component. A per-component scope would cost a scope allocation per instance for the same
// guarantee, because the slot's linked token already gives each effect its own cancellation unit.

#pragma once

#include "tessera/appfw/service_id.hpp"
#include "tessera/appfw/task_scope.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/task.hpp"
#include "tessera/runtime/task_context.hpp"
#include "tessera/runtime/task_time.hpp"

namespace tessera::appfw {

// The cancellation unit of one effect's current run. Held by the component; cancelled by
// `AsyncEffectHost::cancel` / `begin`. A default slot has no run.
struct AsyncEffectSlot {
    runtime::CancellationSource run;
    bool started = false;
};

class AsyncEffectHost {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.async_effects");

    // All four are borrowed and must outlive the host and every task spawned through it.
    // `completions` is the queue `scope` resumes its children on.
    AsyncEffectHost(TaskScope& scope, runtime::Clock& clock, runtime::TimerQueue& timers,
                    runtime::CompletionQueue& completions) noexcept;

    AsyncEffectHost(const AsyncEffectHost&) = delete;
    AsyncEffectHost& operator=(const AsyncEffectHost&) = delete;

    // Ends the slot's previous run (if any) and returns the context the next run's coroutine must
    // be created with: the slot's fresh token, the scope's queue and priority, the clock and the
    // timer queue.
    [[nodiscard]] runtime::TaskContext begin(AsyncEffectSlot& slot);

    // Starts `task` under the scope. False when the scope refused it (closed, cancelled or full);
    // the effect then simply does not run, it never runs detached.
    bool spawn(runtime::Task<void> task);

    // Cancels the slot's run. Idempotent; a slot that never started, or whose run finished, is a
    // no-op. The task observes it at its next resume, never mid-step.
    void cancel(AsyncEffectSlot& slot) noexcept;

    // Runs started and runs the scope refused, for diagnostics and tests.
    [[nodiscard]] std::size_t started() const noexcept {
        return started_;
    }
    [[nodiscard]] std::size_t refused() const noexcept {
        return refused_;
    }

private:
    TaskScope* scope_;
    runtime::Clock* clock_;
    runtime::TimerQueue* timers_;
    runtime::CompletionQueue* completions_;
    std::size_t started_ = 0;
    std::size_t refused_ = 0;
};

} // namespace tessera::appfw
