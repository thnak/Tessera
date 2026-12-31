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

#include "tessera/appfw/async_join.hpp"
#include "tessera/appfw/delivery_gate.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/appfw/task_scope.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/task.hpp"
#include "tessera/runtime/task_context.hpp"
#include "tessera/runtime/task_time.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::appfw {

// The cancellation unit of one effect's current run. Held by the component; cancelled by
// `AsyncEffectHost::cancel` / `begin`. A default slot has no run.
struct AsyncEffectSlot {
    runtime::CancellationSource run;
    bool started = false;
    // ADR-124 (async event handlers): a run is in flight, and which run it is. `begin` sets one and
    // bumps the other; `cancel` clears `running`; the run itself ends with `finish`. A late
    // `finish` of a replaced run carries an old generation and changes nothing.
    bool running = false;
    std::uint32_t generation = 0;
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

    // ADR-124 decision 12: a non-idempotent handler is not replaced while its run is in flight; the
    // second start is ignored and counted. `busy` is that test, `note_ignored` the count.
    [[nodiscard]] static bool busy(const AsyncEffectSlot& slot) noexcept {
        return slot.running;
    }
    void note_ignored() noexcept {
        ++ignored_;
    }
    // The run of generation `generation` ended normally: the slot is free again. A replaced or
    // cancelled run never calls it (its token stops it first), and a stale one is ignored.
    static void finish(AsyncEffectSlot& slot, std::uint32_t generation) noexcept {
        if (slot.running && slot.generation == generation) {
            slot.running = false;
        }
    }
    // The scope refused the run (closed, cancelled or full, ADR-124 decision 6): the slot is freed
    // and the refusal is a counted failure of kind `Budget`, not a throw.
    void refuse(AsyncEffectSlot& slot, std::string_view site) noexcept;

    // A run that ended in an error nothing caught (a failed awaited service call outside a `catch`,
    // or a `try` with only a `finally`): the generated coroutine reports it here instead of letting
    // an exception leave the task (issue #1524). It is counted, kept as the last failure (bounded)
    // and handed to the sink the owner installed, which is where an error boundary or the
    // diagnostics log attaches. Never throws; a cancelled run is not a failure and never reports.
    using FailureSink = void (*)(void* context, std::string_view effect, std::string_view message);
    void set_failure_sink(FailureSink sink, void* context) noexcept {
        sink_ = sink;
        sink_context_ = context;
    }
    void report_failure(std::string_view effect, std::string_view message) noexcept;
    [[nodiscard]] std::size_t failures() const noexcept {
        return failures_;
    }
    [[nodiscard]] std::string_view last_failure() const noexcept {
        return last_failure_;
    }

    // Runs started and runs the scope refused, for diagnostics and tests.
    [[nodiscard]] std::size_t started() const noexcept {
        return started_;
    }
    [[nodiscard]] std::size_t refused() const noexcept {
        return refused_;
    }
    // Starts of a non-idempotent handler that were ignored because its run was in flight.
    [[nodiscard]] std::size_t ignored() const noexcept {
        return ignored_;
    }

    // ADR-124 decision 1.7: a run whose resource key changed under it was dropped. The generated
    // code counts it here.
    void note_stale_drop() noexcept {
        ++stale_dropped_;
    }
    [[nodiscard]] std::size_t stale_dropped() const noexcept {
        return stale_dropped_;
    }

    // ADR-124 decision 4: while the app is suspended, runs wait between their steps
    // (`delivery_gate.hpp`). A host passes its app state on; `BackgroundCoordinator` does it for a
    // host attached to it. Waking posts the waiting runs in order.
    void set_suspended(bool suspended) {
        if (suspended) {
            gate_.shut();
        } else {
            gate_.open();
        }
    }
    [[nodiscard]] bool suspended() const noexcept {
        return gate_.is_shut();
    }
    // What a generated run awaits after each step; false ends the run.
    [[nodiscard]] DeliveryGate::Delivery deliver() noexcept {
        return gate_.wait();
    }
    // Runs waiting now, and runs dropped because more than `kParkedCompletions` waited.
    [[nodiscard]] std::size_t parked() const noexcept {
        return gate_.parked();
    }
    [[nodiscard]] std::size_t parked_dropped() const noexcept {
        return gate_.dropped();
    }

private:
    DeliveryGate gate_;
    TaskScope* scope_;
    runtime::Clock* clock_;
    runtime::TimerQueue* timers_;
    runtime::CompletionQueue* completions_;
    std::size_t started_ = 0;
    std::size_t refused_ = 0;
    std::size_t ignored_ = 0;
    std::size_t stale_dropped_ = 0;
    std::size_t failures_ = 0;
    FailureSink sink_ = nullptr;
    void* sink_context_ = nullptr;
    std::string last_failure_;
};

} // namespace tessera::appfw
