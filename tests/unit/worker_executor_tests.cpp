// SPDX-License-Identifier: MIT

#include "tessera/runtime/worker_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <atomic>
#include <chrono>
#include <future>
#include <latch>
#include <thread>

namespace {

using tessera::runtime::CancellationSource;
using tessera::runtime::CompletionPriority;
using tessera::runtime::CompletionQueue;
using tessera::runtime::ShutdownOutcome;
using tessera::runtime::WorkerExecutor;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "worker_executor: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    {
        CompletionQueue completions(64);
        WorkerExecutor executor(completions, {2, 16});
        std::atomic<int> ran{0};
        std::atomic<int> completed{0};
        for (int i = 0; i < 8; ++i) {
            if (!expect(executor.post(CompletionPriority::Visible,
                                      [&ran, &completed] {
                                          ++ran;
                                          ++completed;
                                      }),
                        "post task")) {
                return 1;
            }
        }
        executor.shutdown();
        executor.shutdown();
        const std::size_t drained = completions.run(64);
        if (!expect(drained == 8, "all completions drained") ||
            !expect(ran == 8, "all tasks ran") ||
            !expect(completed == 8, "completion callbacks ran") ||
            !expect(executor.stats().executed == 8, "executor executed stat") ||
            !expect(executor.stats().pending == 0, "executor queue drained")) {
            return 2;
        }
    }

    {
        CompletionQueue completions(8);
        WorkerExecutor executor(completions);
        CancellationSource source;
        const auto token = source.token();
        source.cancel();
        std::atomic<int> ran{0};
        if (!expect(!executor.post([&ran] { ++ran; }, token), "pre-cancelled task rejected") ||
            !expect(executor.stats().cancelled == 1, "cancelled stat")) {
            return 3;
        }
        executor.shutdown();
        if (!expect(ran == 0, "cancelled task did not run")) {
            return 4;
        }
    }

    {
        CompletionQueue completions(8);
        WorkerExecutor executor(completions, {1, 1});
        std::latch started(1);
        std::latch release(1);
        if (!expect(executor.post([&started, &release] {
                started.count_down();
                release.wait();
            }),
                    "post blocking task")) {
            return 5;
        }
        started.wait();
        if (!expect(executor.post([] {}), "queue accepts one waiting task") ||
            !expect(!executor.post([] {}), "queue rejects overflow") ||
            !expect(executor.stats().dropped == 1, "dropped stat")) {
            return 6;
        }
        release.count_down();
        executor.shutdown();
        if (!expect(executor.stats().executed == 2, "drained queued task on shutdown")) {
            return 7;
        }
    }

    {
        CompletionQueue completions(8);
        WorkerExecutor executor(completions);
        std::atomic<int> ran{0};
        // Keep the only worker busy so the completion post queues behind it. Checking right after
        // post() would race with a worker that is already free, and a fast one passes or fails
        // the "not posted yet" check depending on scheduling.
        std::latch busy_started(1);
        std::latch release_worker(1);
        if (!expect(executor.post([&] {
                busy_started.count_down();
                release_worker.wait();
            }),
                    "post blocking task")) {
            return 8;
        }
        busy_started.wait();
        if (!expect(executor.post(CompletionPriority::Background, [&ran] { ++ran; }),
                    "post background completion") ||
            !expect(completions.pending(CompletionPriority::Background) == 0,
                    "completion waits for task")) {
            release_worker.count_down();
            return 8;
        }
        release_worker.count_down();
        executor.shutdown();
        if (!expect(completions.pending(CompletionPriority::Background) == 1,
                    "background completion posted") ||
            !expect(completions.run(4) == 1, "background completion drained") ||
            !expect(ran == 1, "completion ran")) {
            return 9;
        }
    }

    {
        CompletionQueue completions(4);
        WorkerExecutor executor(completions);
        if (!expect(!executor.post(std::function<void()>{}), "empty task rejected")) {
            return 10;
        }
        executor.shutdown();
    }

    {
        // A drained shutdown reports Drained and leaves no abandoned work (issue #1859).
        CompletionQueue completions(8);
        WorkerExecutor executor(completions, WorkerExecutor::Config{2, 16, 5.0});
        std::atomic<int> ran{0};
        for (int i = 0; i < 4; ++i) {
            if (!expect(executor.post([&ran] { ++ran; }), "post task before drain")) {
                return 11;
            }
        }
        const ShutdownOutcome outcome = executor.shutdown();
        if (!expect(outcome == ShutdownOutcome::Drained, "shutdown drained within the deadline") ||
            !expect(ran == 4, "queued tasks ran before shutdown returned") ||
            !expect(executor.stats().abandoned_workers == 0 &&
                        executor.stats().abandoned_tasks == 0,
                    "no work was abandoned") ||
            !expect(executor.shutdown() == ShutdownOutcome::Drained,
                    "shutdown outcome is idempotent")) {
            return 12;
        }
        completions.run(16);
    }

    {
        // A worker stuck in a blocking call must not hold shutdown past the deadline (issue #1859):
        // the busy worker is detached, a queued task is dropped, and the outcome is provided.
        CompletionQueue completions(8);
        WorkerExecutor executor(completions, WorkerExecutor::Config{1, 8, 0.05});
        std::promise<void> started;
        std::promise<void> release;
        std::promise<void> finished;
        auto started_future = started.get_future();
        auto release_future = release.get_future();
        auto finished_future = finished.get_future();
        std::atomic<bool> queued_ran{false};
        if (!expect(executor.post([&] {
                started.set_value();
                release_future.wait();
                finished.set_value();
            }),
                    "post blocking task")) {
            return 13;
        }
        if (!expect(started_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                    "blocking task started") ||
            !expect(executor.post([&queued_ran] { queued_ran = true; }),
                    "queued task accepted while the worker is blocked")) {
            release.set_value();
            return 14;
        }
        const tessera::runtime::AbandonmentTotals before = tessera::runtime::abandonment_totals();
        const ShutdownOutcome outcome = executor.shutdown();
        const tessera::runtime::AbandonmentTotals after = tessera::runtime::abandonment_totals();
        if (!expect(outcome == ShutdownOutcome::Abandoned,
                    "shutdown abandons a stuck worker at the deadline") ||
            !expect(after.workers == before.workers + 1 && after.tasks == before.tasks + 1,
                    "the process totals count what this shutdown abandoned") ||
            !expect(executor.stats().abandoned_workers == 1, "abandoned worker counted") ||
            !expect(executor.stats().abandoned_tasks == 1, "queued task dropped and counted") ||
            !expect(executor.stats().active == 1, "the stuck task is still active") ||
            !expect(executor.shutdown() == ShutdownOutcome::Abandoned,
                    "abandoned outcome is idempotent")) {
            release.set_value();
            return 15;
        }
        release.set_value();
        if (!expect(finished_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                    "the stuck task returns after release") ||
            !expect(!queued_ran.load(), "the dropped queued task never ran")) {
            return 16;
        }
    }

    tessera::testing::out() << "worker_executor: ok\n";
    return 0;
}
