// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/cache_line.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/io_task_executor.hpp"
#include "tessera/runtime/worker_executor.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>

namespace tessera::runtime {

namespace detail {

// Cache-line-separated counter groups of one worker I/O lane (security review finding C1).
// Declared here only so `cache_line_tests` can assert the separation; the shared state that owns
// them is private to `WorkerIoExecutor`.
struct WorkerIoExecutorLaneCounters {
    struct UiCounters {
        std::atomic<std::size_t> posted{0};
        std::atomic<std::size_t> rejected{0};
        std::atomic<std::size_t> peak_in_flight{0};
        std::atomic<bool> stopping{false};
    };
    struct WorkerCounters {
        std::atomic<std::size_t> started{0};
        std::atomic<std::size_t> completed{0};
        std::atomic<std::size_t> failed{0};
        std::atomic<std::size_t> completions_dropped{0};
    };
    // Written by both threads, so it gets a line of its own: its CAS traffic must not invalidate
    // the counters on either side.
    struct SharedCounters {
        std::atomic<std::size_t> in_flight{0};
        std::atomic<bool> abandoned{false};
    };

    TESSERA_CACHE_LINE_BEGIN
    ::tessera::detail::CacheLine<UiCounters> ui;
    ::tessera::detail::CacheLine<WorkerCounters> worker;
    ::tessera::detail::CacheLine<SharedCounters> shared;
    TESSERA_CACHE_LINE_END
};

struct WorkerIoExecutorState;

} // namespace detail

// Production `IoTaskExecutor`: two bounded front ends over owned `WorkerExecutor` pools, one per
// I/O lane, with completions posted back to the shared `CompletionQueue` the UI thread drains.
//
//   * Interactive (a user is waiting) and background (deferred writes, journals, caches,
//     recording) have separate in-flight bounds, queue capacities and worker pools, so background
//     saturation can neither reject nor starve interactive work (issue #1859);
//   * at the lane's bound `post()` returns false and counts a rejection; it never blocks and never
//     runs the job inline;
//   * a slot is released as soon as the I/O body finishes, before the completion is posted;
//   * an exception from the I/O body is caught here and counted as `failed` (ADR-025), and the slot
//     is still released;
//   * shutdown() stops accepting work, drains both lanes within one shared deadline (config
//     `shutdown_deadline_seconds`), and abandons still-busy workers on expiry (ADR-146).
//
// Threading: `post()` runs on the UI thread; `stats()` may be read from any thread. Completions
// run on whichever thread drains the queue (the UI thread in the app), never on the worker's stack.
class WorkerIoExecutor final : public IoTaskExecutor {
public:
    struct Config {
        // Interactive lane: queue+run bound, worker threads, handoff capacity and completion.
        std::size_t max_in_flight = 4;
        std::size_t workers = 2;
        std::size_t queue_capacity = 64;
        CompletionPriority priority = CompletionPriority::Visible;
        // Background lane: independent bounds and worker pool.
        std::size_t background_max_in_flight = 4;
        std::size_t background_workers = 1;
        std::size_t background_queue_capacity = 64;
        CompletionPriority background_priority = CompletionPriority::Background;
        // Total seconds shutdown() waits across both lanes; 0 abandons immediately (#1859).
        double shutdown_deadline_seconds = 2.5;
    };

    struct Stats {
        // Totals across both lanes (kept at the top level for existing readers).
        std::size_t posted = 0;
        std::size_t started = 0;
        std::size_t completed = 0;
        std::size_t failed = 0;
        std::size_t rejected = 0;
        std::size_t in_flight = 0;
        std::size_t peak_in_flight = 0;
        // Completions the queue refused (a full `CompletionQueue`). The I/O body already ran, so
        // the module that submitted the task is responsible for its own state in that case.
        std::size_t completions_dropped = 0;
        // Per-lane breakdown, including the bound each lane was configured with.
        IoLaneStats interactive;
        IoLaneStats background;
        // Workers detached and queued tasks discarded by an abandoned shutdown (#1859).
        std::size_t abandoned_workers = 0;
        std::size_t abandoned_tasks = 0;
    };

    explicit WorkerIoExecutor(CompletionQueue& completions);
    WorkerIoExecutor(CompletionQueue& completions, Config config);
    ~WorkerIoExecutor() override;

    WorkerIoExecutor(const WorkerIoExecutor&) = delete;
    WorkerIoExecutor& operator=(const WorkerIoExecutor&) = delete;

    // Enqueues `task.work` in `task.lane` and posts `task.completion` at that lane's priority.
    // Returns false for an invalid task, when stopping, or at the lane's in-flight bound.
    bool post(IoTask task) override;

    [[nodiscard]] std::size_t capacity() const noexcept override;
    [[nodiscard]] std::size_t capacity(IoLane lane) const noexcept override;

    // Stops accepting work, drains both lanes within the configured deadline, joins finished
    // workers, and detaches any still stuck in a call. Idempotent; first outcome is sticky.
    ShutdownOutcome shutdown();

    [[nodiscard]] Stats stats() const;

private:
    Config config_;
    std::shared_ptr<detail::WorkerIoExecutorState> state_;
    WorkerExecutor interactive_workers_;
    WorkerExecutor background_workers_;
    mutable std::mutex shutdown_mutex_;
    ShutdownOutcome outcome_ = ShutdownOutcome::Drained;
    bool shutdown_started_ = false;
};

} // namespace tessera::runtime
