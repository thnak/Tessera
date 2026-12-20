// SPDX-License-Identifier: MIT
//
// The I/O executor seam (ADR-050 AF7, issue #179; I/O lanes, issue #1859). Layer 0 already owns
// the *mechanisms*: the bounded `WorkerExecutor` thread pool, the bounded in-flight front end
// `IoExecutor`, and the `CompletionQueue` the UI thread drains. What a module that does blocking
// I/O needs is the *interface* it can be handed, so the module's own code never names a thread:
//
//   * production: `WorkerIoExecutor` (bounded interactive and background pools, completion posted
//     to the shared `CompletionQueue`);
//   * tests: `ManualIoExecutor`, drained by hand, with no thread, no sleep and no wall clock.
//
// Why the seam lives here and not in `appfw`: ADR-050 section 1 lists executors in layer 0 and rule
// 1 says layer 0 gains seams, not concepts. An abstract executor is the same kind of thing as the
// other executors already in this directory, and a layer-1 module that invented its own would force
// every other module to depend on it. The storage module (layer 1) only consumes this header.
//
// Rules this seam keeps, inherited from ADR-021:
//   * a submission never runs the work inline: `post()` only enqueues, so a caller on the UI thread
//     cannot accidentally perform the blocking call;
//   * the completion never runs on the worker's stack: it is delivered through the queue the UI
//     thread drains, so the module's callback mutates UI state on the UI thread;
//   * nothing is detached except the shutdown-deadline exit exception recorded in ADR-146.

#pragma once

#include "tessera/runtime/io_health.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>

namespace tessera::runtime {

// Which priority pool an I/O task belongs to (issue #1859). The interactive lane is for work a
// user is waiting on (a settings save, a read the UI must render); the background lane is for
// deferred writes, journals, caches and recording. Separate bounds and worker pools mean
// background saturation never rejects or starves interactive work.
enum class IoLane : std::uint8_t {
    Interactive = 0,
    Background = 1,
};

// Per-lane snapshot of an I/O executor. The fields mirror the aggregated stats without losing
// which lane saturated, failed or dropped a completion.
struct IoLaneStats {
    std::size_t posted = 0;
    std::size_t started = 0;
    std::size_t completed = 0;
    std::size_t failed = 0;
    std::size_t rejected = 0;
    std::size_t in_flight = 0;
    std::size_t peak_in_flight = 0;
    std::size_t completions_dropped = 0;
    std::size_t capacity = 0;
    // Times the lane's OS priority hint was refused (issue #1859). Best effort, never fatal.
    std::size_t priority_hint_failures = 0;
};

// A blocking unit of work plus the callback that delivers its result back to the UI thread.
//
// `work` runs on an executor thread and must not throw and must not touch UI state. `completion`
// runs later, on the thread that drains the `CompletionQueue`; it may be empty. A completion that
// has been posted can still be dropped by a full queue, so `work` is where a module must release
// the resources it reserved for the submission.
struct IoTask {
    std::function<void()> work;
    std::function<void()> completion;
    // Defaults to the interactive lane so existing callers keep their meaning; deferred work opts
    // into `Background` explicitly.
    IoLane lane = IoLane::Interactive;

    [[nodiscard]] bool valid() const noexcept {
        return static_cast<bool>(work);
    }
};

class IoTaskExecutor {
public:
    virtual ~IoTaskExecutor() = default;

    IoTaskExecutor(const IoTaskExecutor&) = delete;
    IoTaskExecutor& operator=(const IoTaskExecutor&) = delete;

    // False for an invalid task or when the executor is at capacity/stopping. Never runs `work`
    // before returning.
    virtual bool post(IoTask task) = 0;

    // Total tasks that may be queued or running at once across both lanes.
    [[nodiscard]] virtual std::size_t capacity() const noexcept = 0;

    // The bound for one lane. A module sizes its own bound per lane from this. The default returns
    // `capacity()`, so an implementation that does not split lanes stays a legal executor.
    [[nodiscard]] virtual std::size_t capacity(IoLane) const noexcept {
        return capacity();
    }

    // Pending count, age of the oldest pending task and the congestion state derived from them
    // (issue #1859, ADR-147 decision 5). The default reports an empty snapshot, so an executor that
    // does not track health stays a legal implementation.
    [[nodiscard]] virtual IoHealth health() const {
        return {};
    }

    // One lane's cumulative counters. A continuous writer reads this (and `health()`) to observe
    // back-pressure: a refused `post()` is counted here, never silently discarded. The default
    // reports only the lane's bound.
    [[nodiscard]] virtual IoLaneStats lane_stats(IoLane lane) const {
        IoLaneStats stats;
        stats.capacity = capacity(lane);
        return stats;
    }

protected:
    IoTaskExecutor() = default;
};

} // namespace tessera::runtime
