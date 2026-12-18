// SPDX-License-Identifier: MIT
//
// Runtime I/O lanes and bounded shutdown (issue #1859). Deterministic cases drive
// `ManualIoExecutor`; the production `WorkerIoExecutor` cases use real threads with latches and
// futures so the assertion holds regardless of scheduling.

#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/runtime/worker_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <vector>

namespace {

using tessera::runtime::CompletionQueue;
using tessera::runtime::IoLane;
using tessera::runtime::IoTask;
using tessera::runtime::ManualIoExecutor;
using tessera::runtime::ShutdownOutcome;
using tessera::runtime::WorkerIoExecutor;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "worker_io_executor: " << message << "\n";
    }
    return condition;
}

// Fills the background lane and proves the interactive lane still accepts work and is drained
// first; the completion remains a separate stage.
bool manual_lane_isolation() {
    ManualIoExecutor executor(1, 1);
    if (!expect(executor.capacity(IoLane::Interactive) == 1 &&
                    executor.capacity(IoLane::Background) == 1 && executor.capacity() == 2,
                "per-lane capacities are reported")) {
        return false;
    }
    std::atomic<int> background_ran{0};
    std::atomic<int> interactive_ran{0};
    std::atomic<int> completions{0};
    const bool first_background = executor.post(IoTask{
        [&] { ++background_ran; },
        [&] { ++completions; },
        IoLane::Background,
    });
    const bool second_background = executor.post(IoTask{
        [&] { ++background_ran; },
        [&] { ++completions; },
        IoLane::Background,
    });
    const bool interactive = executor.post(IoTask{
        [&] { ++interactive_ran; },
        [&] { ++completions; },
        IoLane::Interactive,
    });
    if (!expect(first_background, "background lane accepts its first task") ||
        !expect(!second_background, "saturated background lane rejects its next task") ||
        !expect(interactive, "interactive lane accepts work while background is saturated") ||
        !expect(executor.stats().background.rejected == 1, "background rejection counted") ||
        !expect(executor.stats().interactive.rejected == 0, "interactive rejection not counted") ||
        !expect(executor.pending_work(IoLane::Background) == 1 &&
                    executor.pending_work(IoLane::Interactive) == 1,
                "each lane holds its own queue")) {
        return false;
    }
    // Interactive drains before background; a completion only exists after its body ran.
    if (!expect(executor.run_completions(1) == 0, "no completion exists before a body") ||
        !expect(executor.run_one() && interactive_ran == 1 && background_ran == 0 &&
                    executor.pending_completions() == 1,
                "interactive body runs first and enqueues its completion") ||
        !expect(executor.run_one() && background_ran == 1 && executor.pending_completions() == 2,
                "background body runs second") ||
        !expect(executor.run_completions(4) == 2, "both completions become runnable") ||
        !expect(completions == 2, "each completion ran once")) {
        return false;
    }
    const ManualIoExecutor::Stats stats = executor.stats();
    return expect(stats.interactive.completed == 1 && stats.background.completed == 1 &&
                      stats.interactive.capacity == 1 && stats.background.capacity == 1,
                  "per-lane stats report completion and capacity");
}

// The production executor: a blocked background job must not occupy the interactive worker pool
// or its slot bound.
bool worker_lane_isolation() {
    CompletionQueue queue(64);
    WorkerIoExecutor::Config config;
    config.max_in_flight = 1;
    config.workers = 1;
    config.queue_capacity = 4;
    config.background_max_in_flight = 1;
    config.background_workers = 1;
    config.background_queue_capacity = 4;
    config.shutdown_deadline_seconds = 5.0;
    WorkerIoExecutor executor(queue, config);

    std::promise<void> background_started;
    std::promise<void> background_release;
    std::promise<void> background_finished;
    auto background_started_future = background_started.get_future();
    auto background_release_future = background_release.get_future();
    auto background_finished_future = background_finished.get_future();
    const bool posted_background = executor.post(IoTask{
        [&] {
            background_started.set_value();
            background_release_future.wait();
            background_finished.set_value();
        },
        {},
        IoLane::Background,
    });
    if (!expect(posted_background, "background task accepted") ||
        !expect(background_started_future.wait_for(std::chrono::seconds(10)) ==
                    std::future_status::ready,
                "background task started")) {
        background_release.set_value();
        return false;
    }
    const bool second_background = executor.post(IoTask{[] {}, {}, IoLane::Background});
    if (!expect(!second_background, "background bound rejects while saturated") ||
        !expect(executor.stats().background.rejected == 1 &&
                    executor.stats().interactive.rejected == 0,
                "the rejection is attributed to the background lane")) {
        background_release.set_value();
        return false;
    }

    std::promise<void> interactive_started;
    std::atomic<bool> interactive_completion{false};
    auto interactive_started_future = interactive_started.get_future();
    const bool posted_interactive = executor.post(IoTask{
        [&] { interactive_started.set_value(); },
        [&] { interactive_completion = true; },
        IoLane::Interactive,
    });
    if (!expect(posted_interactive, "interactive task accepted while background is blocked") ||
        !expect(interactive_started_future.wait_for(std::chrono::seconds(10)) ==
                    std::future_status::ready,
                "interactive task ran on its own worker")) {
        background_release.set_value();
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!interactive_completion.load() && std::chrono::steady_clock::now() < deadline) {
        queue.run(8);
        std::this_thread::yield();
    }
    if (!expect(interactive_completion.load(), "interactive completion was delivered") ||
        !expect(executor.stats().interactive.completed == 1 &&
                    executor.stats().background.in_flight == 1,
                "lane stats reflect the blocked background task")) {
        background_release.set_value();
        return false;
    }
    background_release.set_value();
    if (!expect(background_finished_future.wait_for(std::chrono::seconds(10)) ==
                    std::future_status::ready,
                "background task finished after release")) {
        return false;
    }
    const ShutdownOutcome outcome = executor.shutdown();
    const WorkerIoExecutor::Stats stats = executor.stats();
    return expect(outcome == ShutdownOutcome::Drained, "executor drained on shutdown") &&
           expect(stats.background.completed == 1 && stats.in_flight == 0,
                  "both lanes completed and released their slots");
}

// A stuck background job is abandoned at the shared shutdown deadline; the queued background task
// is dropped, its completion does not run, and the interactive lane still drains.
bool worker_bounded_shutdown() {
    CompletionQueue queue(64);
    WorkerIoExecutor::Config config;
    config.max_in_flight = 1;
    config.workers = 1;
    config.queue_capacity = 4;
    config.background_max_in_flight = 2;
    config.background_workers = 1;
    config.background_queue_capacity = 4;
    config.shutdown_deadline_seconds = 0.05;
    WorkerIoExecutor executor(queue, config);

    std::promise<void> started;
    std::promise<void> release;
    std::promise<void> finished;
    auto started_future = started.get_future();
    auto release_future = release.get_future();
    auto finished_future = finished.get_future();
    std::atomic<bool> queued_ran{false};
    std::atomic<bool> completion_ran{false};
    const bool posted = executor.post(IoTask{
        [&] {
            started.set_value();
            release_future.wait();
            finished.set_value();
        },
        [&] { completion_ran = true; },
        IoLane::Background,
    });
    if (!expect(posted, "background task accepted") ||
        !expect(started_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                "background task started") ||
        !expect(executor.post(IoTask{[&] { queued_ran = true; }, {}, IoLane::Background}),
                "queued background task accepted")) {
        release.set_value();
        return false;
    }
    const ShutdownOutcome outcome = executor.shutdown();
    if (!expect(outcome == ShutdownOutcome::Abandoned,
                "shutdown abandons a stuck worker at the deadline") ||
        !expect(executor.stats().abandoned_workers == 1, "abandoned worker counted") ||
        !expect(executor.stats().abandoned_tasks == 1, "queued task dropped and counted") ||
        !expect(!executor.post(IoTask{[] {}, {}, IoLane::Interactive}),
                "shutdown rejects new work")) {
        release.set_value();
        return false;
    }
    release.set_value();
    if (!expect(finished_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                "the stuck task returns after release") ||
        !expect(!queued_ran.load(), "the dropped queued task never ran")) {
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (
        (executor.stats().in_flight != 0 || executor.stats().background.completions_dropped != 1) &&
        std::chrono::steady_clock::now() < deadline) {
        std::this_thread::yield();
    }
    const WorkerIoExecutor::Stats stats = executor.stats();
    return expect(stats.in_flight == 0, "abandoned worker released its slot") &&
           expect(stats.background.completions_dropped == 1,
                  "a late completion is dropped after abandonment") &&
           expect(!completion_ran.load(), "the dropped completion never ran");
}

} // namespace

int main() {
    if (!manual_lane_isolation()) {
        return 1;
    }
    if (!worker_lane_isolation()) {
        return 2;
    }
    if (!worker_bounded_shutdown()) {
        return 3;
    }
    tessera::testing::out() << "worker_io_executor: ok\n";
    return 0;
}
