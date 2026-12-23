// SPDX-License-Identifier: MIT

#include "tessera/runtime/worker_executor.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <utility>

namespace tessera::runtime {
namespace {

std::atomic<std::size_t> g_abandoned_workers{0};
std::atomic<std::size_t> g_abandoned_tasks{0};

} // namespace

AbandonmentTotals abandonment_totals() noexcept {
    return {g_abandoned_workers.load(std::memory_order_relaxed),
            g_abandoned_tasks.load(std::memory_order_relaxed)};
}

struct WorkerExecutor::Core {
    CompletionQueue* completions = nullptr;
    Config config;
    mutable std::mutex mutex;
    std::condition_variable wake;
    std::condition_variable drained;
    std::deque<Task> tasks;
    bool stopping = false;
    // Set when the shutdown deadline expired. A late return from a blocked task observes this and
    // does not process more queued work; the detached thread releases its Core reference on exit.
    bool abandoned = false;
    std::size_t active = 0;
    std::size_t live_workers = 0;
    Stats stats;
};

WorkerExecutor::WorkerExecutor(CompletionQueue& completions)
    : WorkerExecutor(completions, Config{}) {}

WorkerExecutor::WorkerExecutor(CompletionQueue& completions, Config config)
    : core_(std::make_shared<Core>()),
      config_(config) {
    config_.workers = std::max<std::size_t>(1, config_.workers);
    config_.capacity = std::max<std::size_t>(1, config_.capacity);
    core_->completions = &completions;
    core_->config = config_;
    try {
        workers_.reserve(config_.workers);
        for (std::size_t i = 0; i < config_.workers; ++i) {
            const std::shared_ptr<Core> core = core_;
            workers_.emplace_back([core] { worker_loop(core); });
            const std::lock_guard<std::mutex> lock(core_->mutex);
            ++core_->live_workers;
        }
    } catch (...) {
        shutdown();
        throw;
    }
}

WorkerExecutor::~WorkerExecutor() {
    shutdown();
}

bool WorkerExecutor::post(std::function<void()> task, CancellationToken token) {
    if (!task) {
        const std::lock_guard<std::mutex> lock(core_->mutex);
        ++core_->stats.dropped;
        return false;
    }
    if (token.cancelled()) {
        const std::lock_guard<std::mutex> lock(core_->mutex);
        ++core_->stats.cancelled;
        return false;
    }

    const std::lock_guard<std::mutex> lock(core_->mutex);
    if (core_->stopping || core_->tasks.size() >= core_->config.capacity) {
        ++core_->stats.dropped;
        return false;
    }
    core_->tasks.push_back(Task{std::move(task), std::move(token)});
    ++core_->stats.posted;
    core_->wake.notify_one();
    return true;
}

bool WorkerExecutor::post(CompletionPriority priority, std::function<void()> completion,
                          CancellationToken token) {
    const std::shared_ptr<Core> core = core_;
    return post(
        [core, priority, completion = std::move(completion), token]() mutable {
            CompletionQueue* queue = core->completions;
            if (queue != nullptr) {
                queue->post(priority, std::move(completion), token);
            }
        },
        token);
}

ShutdownOutcome WorkerExecutor::shutdown() {
    return shutdown_for(config_.shutdown_deadline_seconds);
}

ShutdownOutcome WorkerExecutor::shutdown_for(double deadline_seconds) {
    const std::lock_guard<std::mutex> shutdown_lock(shutdown_mutex_);
    if (shutdown_started_) {
        return outcome_;
    }
    shutdown_started_ = true;

    Core& core = *core_;
    {
        const std::lock_guard<std::mutex> lock(core.mutex);
        core.stopping = true;
    }
    core.wake.notify_all();

    const double budget =
        (std::isfinite(deadline_seconds) && deadline_seconds > 0.0) ? deadline_seconds : 0.0;
    bool drained = false;
    {
        std::unique_lock<std::mutex> lock(core.mutex);
        if (budget == 0.0) {
            drained = core.live_workers == 0;
        } else {
            drained = core.drained.wait_for(lock, std::chrono::duration<double>(budget),
                                            [&core] { return core.live_workers == 0; });
        }
    }

    if (drained) {
        for (std::thread& worker : workers_) {
            if (worker.joinable()) {
                worker.join();
            }
        }
        workers_.clear();
        outcome_ = ShutdownOutcome::Drained;
        return outcome_;
    }

    {
        const std::lock_guard<std::mutex> lock(core.mutex);
        core.abandoned = true;
        core.stats.abandoned_workers += core.live_workers;
        core.stats.abandoned_tasks += core.tasks.size();
        g_abandoned_workers.fetch_add(core.live_workers, std::memory_order_relaxed);
        g_abandoned_tasks.fetch_add(core.tasks.size(), std::memory_order_relaxed);
        core.tasks.clear();
    }
    // Detach rather than join: a worker blocked in a syscall cannot be interrupted, and the
    // process must be allowed to exit. The detached loop holds a shared reference to `core`, so
    // when it eventually returns it can release its state without touching this object.
    core.wake.notify_all();
    for (std::thread& worker : workers_) {
        if (worker.joinable()) {
            worker.detach();
        }
    }
    workers_.clear();
    outcome_ = ShutdownOutcome::Abandoned;
    return outcome_;
}

WorkerExecutor::Stats WorkerExecutor::stats() const {
    const std::lock_guard<std::mutex> lock(core_->mutex);
    Stats result = core_->stats;
    result.pending = core_->tasks.size();
    result.active = core_->active;
    return result;
}

std::size_t WorkerExecutor::pending() const {
    const std::lock_guard<std::mutex> lock(core_->mutex);
    return core_->tasks.size();
}

void WorkerExecutor::worker_loop(const std::shared_ptr<Core>& core) {
    // A start hook (the background lane's OS priority hint, issue #1859) is best effort: it runs
    // once on this thread and an exception is swallowed rather than keeping the worker from work.
    if (core->config.on_worker_start) {
        try {
            core->config.on_worker_start();
        } catch (...) {
        }
    }
    for (;;) {
        Task task;
        const bool exit = [&] {
            std::unique_lock<std::mutex> lock(core->mutex);
            core->wake.wait(lock, [&core] { return core->stopping || !core->tasks.empty(); });
            if (core->stopping && (core->tasks.empty() || core->abandoned)) {
                return true;
            }
            task = std::move(core->tasks.front());
            core->tasks.pop_front();
            ++core->active;
            return false;
        }();
        if (exit) {
            {
                const std::lock_guard<std::mutex> lock(core->mutex);
                --core->live_workers;
            }
            core->drained.notify_all();
            return;
        }

        if (task.token.cancelled()) {
            const std::lock_guard<std::mutex> lock(core->mutex);
            ++core->stats.cancelled;
            --core->active;
            if (core->stopping && core->tasks.empty()) {
                core->drained.notify_all();
            }
            continue;
        }

        task.function();

        const std::lock_guard<std::mutex> lock(core->mutex);
        ++core->stats.executed;
        --core->active;
        if (core->stopping && core->tasks.empty()) {
            core->drained.notify_all();
        }
    }
}

} // namespace tessera::runtime
