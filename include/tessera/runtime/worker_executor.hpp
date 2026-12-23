// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/runtime/async.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace tessera::runtime {

// What `WorkerExecutor::shutdown()` did (issue #1859).
enum class ShutdownOutcome : std::uint8_t {
    // Every queued task ran and every worker exited before the deadline.
    Drained = 0,
    // The deadline expired: workers still inside a call were detached and queued tasks dropped.
    // This is the single exception to ADR-021's "no detached tasks" rule, reserved for process
    // exit.
    Abandoned = 1,
};

// Everything every abandoned shutdown in this process left behind, whichever object owned the pool.
// Cumulative and never reset: an owner that reports it takes the difference against its own start.
struct AbandonmentTotals {
    std::size_t workers = 0;
    std::size_t tasks = 0;
};
[[nodiscard]] AbandonmentTotals abandonment_totals() noexcept;

// Bounded pool of owned worker threads. Tasks run off the UI thread and usually post their
// result back through the shared CompletionQueue (the priority overload does that for you).
// shutdown() stops accepting work, drains already-queued tasks up to a deadline, and joins the
// workers; on deadline expiry the still-busy workers are detached so a blocking syscall cannot
// hold the process alive forever.
class WorkerExecutor {
public:
    struct Config {
        std::size_t workers = 1;
        std::size_t capacity = 256;
        // Seconds shutdown() waits for the pool to drain before abandoning busy workers (#1859).
        // 0 abandons immediately without waiting; non-finite values are treated as 0.
        double shutdown_deadline_seconds = 2.5;
        // Runs once at the start of each worker thread (issue #1859). It is where the background
        // lane applies its OS priority hint; a failure is the caller's to count, and an exception
        // is swallowed so a hint can never keep a worker from running.
        std::function<void()> on_worker_start{};
    };

    struct Stats {
        std::size_t posted = 0;
        std::size_t executed = 0;
        std::size_t cancelled = 0;
        std::size_t dropped = 0;
        std::size_t pending = 0;
        std::size_t active = 0;
        // Workers left detached by an abandoned shutdown (still inside a blocking call).
        std::size_t abandoned_workers = 0;
        // Queued tasks discarded by an abandoned shutdown (they never ran).
        std::size_t abandoned_tasks = 0;
    };

    explicit WorkerExecutor(CompletionQueue& completions);
    WorkerExecutor(CompletionQueue& completions, Config config);
    ~WorkerExecutor();

    WorkerExecutor(const WorkerExecutor&) = delete;
    WorkerExecutor& operator=(const WorkerExecutor&) = delete;

    // Runs `task` on a worker. Returns false for an empty/cancelled task or when stopping/full.
    bool post(std::function<void()> task, CancellationToken token = {});

    // Wraps `task` so it runs on a worker and posts `completion` to the shared queue with
    // `priority`; the caller's cancellation token gates both the run and the completion.
    bool post(CompletionPriority priority, std::function<void()> completion,
              CancellationToken token = {});

    // Stops accepting work, drains queued/running tasks up to `Config::shutdown_deadline_seconds`,
    // joins every worker that finished, and detaches any still busy. Idempotent; the first call's
    // outcome is sticky.
    ShutdownOutcome shutdown();

    // Same, with an explicit budget in seconds (0 abandons immediately without waiting). Only the
    // first shutdown call has an effect; later calls return the first outcome.
    ShutdownOutcome shutdown_for(double deadline_seconds);

    [[nodiscard]] Stats stats() const;
    [[nodiscard]] std::size_t pending() const;

private:
    struct Core;
    struct Task {
        std::function<void()> function;
        CancellationToken token;
    };

    // Static so a detached worker loop never carries a pointer to a destroyed WorkerExecutor.
    static void worker_loop(const std::shared_ptr<Core>& core);

    // Shared so an abandoned worker that returns from a blocked call can finish its bookkeeping
    // without touching a destroyed WorkerExecutor (the worker loop holds a reference).
    std::shared_ptr<Core> core_;
    Config config_;
    mutable std::mutex shutdown_mutex_;
    std::vector<std::thread> workers_;
    ShutdownOutcome outcome_ = ShutdownOutcome::Drained;
    bool shutdown_started_ = false;
};

} // namespace tessera::runtime
