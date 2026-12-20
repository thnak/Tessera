// SPDX-License-Identifier: MIT

#include "io_health_tracker.hpp"
#include "tessera/hal/io_priority.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/worker_io_executor.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace tessera::runtime {
namespace {

void update_peak(std::atomic<std::size_t>& peak, std::size_t value) {
    std::size_t current = peak.load(std::memory_order_relaxed);
    while (current < value) {
        if (peak.compare_exchange_weak(current, value, std::memory_order_relaxed)) {
            return;
        }
    }
}

[[nodiscard]] WorkerIoExecutor::Config normalize_config(WorkerIoExecutor::Config config) {
    config.max_in_flight = std::max<std::size_t>(1, config.max_in_flight);
    config.workers = std::max<std::size_t>(1, config.workers);
    config.queue_capacity = std::max(config.queue_capacity, config.max_in_flight);
    config.background_max_in_flight = std::max<std::size_t>(1, config.background_max_in_flight);
    config.background_workers = std::max<std::size_t>(1, config.background_workers);
    config.background_queue_capacity =
        std::max(config.background_queue_capacity, config.background_max_in_flight);
    return config;
}

} // namespace

namespace detail {
TESSERA_CACHE_LINE_BEGIN
struct WorkerIoExecutorState {
    CompletionQueue* completions = nullptr;
    WorkerIoExecutor::Config config;
    WorkerIoExecutorLaneCounters lanes[2];
    struct TotalCounters {
        std::atomic<std::size_t> in_flight{0};
        std::atomic<std::size_t> peak_in_flight{0};
    };
    ::tessera::detail::CacheLine<TotalCounters> total;
    // Health bookkeeping (ADR-147 decision 5): post times per lane, plus the clock and thresholds
    // a snapshot needs. Not hot-path: one push/pop per admitted task under the lane's own lock.
    const Clock* clock = nullptr;
    IoCongestionThresholds thresholds;
    IoHealthTracker tracker;
};
TESSERA_CACHE_LINE_END
} // namespace detail

namespace {

using State = detail::WorkerIoExecutorState;

[[nodiscard]] double now_seconds(const State& state) {
    return state.clock != nullptr ? state.clock->now_seconds() : hal::steady_now_seconds();
}

bool reserve_slot(State& state, std::size_t index, double now) {
    const std::size_t limit =
        index == 0 ? state.config.max_in_flight : state.config.background_max_in_flight;
    auto& shared = state.lanes[index].shared.in_flight;
    std::size_t current = shared.load(std::memory_order_relaxed);
    while (current < limit) {
        if (shared.compare_exchange_weak(current, current + 1, std::memory_order_acq_rel)) {
            update_peak(state.lanes[index].ui.peak_in_flight, current + 1);
            state.total.in_flight.fetch_add(1, std::memory_order_relaxed);
            update_peak(state.total.peak_in_flight,
                        state.total.in_flight.load(std::memory_order_relaxed));
            state.tracker.began(index == 0 ? IoLane::Interactive : IoLane::Background, now);
            return true;
        }
    }
    return false;
}

void release_slot(State& state, std::size_t index, double posted_at) {
    state.tracker.finished(index == 0 ? IoLane::Interactive : IoLane::Background, posted_at);
    state.lanes[index].shared.in_flight.fetch_sub(1, std::memory_order_acq_rel);
    state.total.in_flight.fetch_sub(1, std::memory_order_relaxed);
}

// Releases the reserved slot when the wrapper runs, or when an abandoned shutdown destroys the
// queued wrapper without running it.
struct SlotGuard {
    std::shared_ptr<State> state;
    std::size_t index = 0;
    double posted_at = 0.0;
    bool active = true;

    SlotGuard(std::shared_ptr<State> in_state, std::size_t in_index, double in_posted_at)
        : state(std::move(in_state)),
          index(in_index),
          posted_at(in_posted_at) {}

    SlotGuard(const SlotGuard&) = delete;
    SlotGuard& operator=(const SlotGuard&) = delete;

    ~SlotGuard() {
        if (active) {
            release_slot(*state, index, posted_at);
        }
    }

    void release() {
        if (active) {
            active = false;
            release_slot(*state, index, posted_at);
        }
    }
};

IoLaneStats snapshot_lane(const State& state, std::size_t index) {
    const detail::WorkerIoExecutorLaneCounters& lane = state.lanes[index];
    IoLaneStats result;
    result.posted = lane.ui.posted.load(std::memory_order_relaxed);
    result.rejected = lane.ui.rejected.load(std::memory_order_relaxed);
    result.peak_in_flight = lane.ui.peak_in_flight.load(std::memory_order_relaxed);
    result.started = lane.worker.started.load(std::memory_order_relaxed);
    result.completed = lane.worker.completed.load(std::memory_order_relaxed);
    result.failed = lane.worker.failed.load(std::memory_order_relaxed);
    result.completions_dropped = lane.worker.completions_dropped.load(std::memory_order_relaxed);
    result.priority_hint_failures =
        lane.worker.priority_hint_failures.load(std::memory_order_relaxed);
    result.in_flight = lane.shared.in_flight.load(std::memory_order_relaxed);
    result.capacity =
        index == 0 ? state.config.max_in_flight : state.config.background_max_in_flight;
    return result;
}

std::unique_ptr<hal::IoPriorityHints> make_owned_hints(const WorkerIoExecutor::Config& config) {
    if (config.background_priority_hints != nullptr || !config.use_native_background_priority) {
        return nullptr;
    }
    return hal::make_native_io_priority_hints();
}

WorkerExecutor::Config background_executor_config(const WorkerIoExecutor::Config& config,
                                                  const std::shared_ptr<State>& state,
                                                  hal::IoPriorityHints* hints) {
    WorkerExecutor::Config result{config.background_workers, config.background_queue_capacity,
                                  config.shutdown_deadline_seconds};
    if (hints != nullptr) {
        result.on_worker_start = [state, hints] {
            bool applied = false;
            try {
                applied = hints->set_thread_class(hal::IoPriorityClass::Background);
            } catch (...) {
                applied = false;
            }
            if (!applied) {
                state->lanes[1].worker.priority_hint_failures.fetch_add(1,
                                                                        std::memory_order_relaxed);
            }
        };
    }
    return result;
}

} // namespace

WorkerIoExecutor::WorkerIoExecutor(CompletionQueue& completions)
    : WorkerIoExecutor(completions, Config{}) {}

WorkerIoExecutor::WorkerIoExecutor(CompletionQueue& completions, Config config)
    : config_(normalize_config(config)),
      owned_hints_(make_owned_hints(config_)),
      state_(std::make_shared<detail::WorkerIoExecutorState>()),
      interactive_workers_(completions,
                           WorkerExecutor::Config{
                               config_.workers,
                               config_.queue_capacity,
                               config_.shutdown_deadline_seconds,
                           }),
      background_workers_(completions,
                          background_executor_config(config_, state_,
                                                     config_.background_priority_hints != nullptr
                                                         ? config_.background_priority_hints
                                                         : owned_hints_.get())) {
    state_->completions = &completions;
    state_->config = config_;
    state_->clock = config_.health_clock;
    state_->thresholds = config_.congestion_thresholds;
    state_->tracker.configure(config_.max_in_flight, config_.background_max_in_flight);
}

WorkerIoExecutor::~WorkerIoExecutor() {
    shutdown();
}

std::size_t WorkerIoExecutor::capacity() const noexcept {
    return config_.max_in_flight + config_.background_max_in_flight;
}

std::size_t WorkerIoExecutor::capacity(IoLane lane) const noexcept {
    return lane == IoLane::Background ? config_.background_max_in_flight : config_.max_in_flight;
}

IoHealth WorkerIoExecutor::health() const {
    const double now = now_seconds(*state_);
    IoHealth result;
    result.interactive = state_->tracker.snapshot(IoLane::Interactive, config_.max_in_flight, now,
                                                  config_.congestion_thresholds);
    result.background = state_->tracker.snapshot(
        IoLane::Background, config_.background_max_in_flight, now, config_.congestion_thresholds);
    return result;
}

IoLaneStats WorkerIoExecutor::lane_stats(IoLane lane) const {
    return snapshot_lane(*state_, lane == IoLane::Background ? 1 : 0);
}

bool WorkerIoExecutor::post(IoTask task) {
    const std::size_t index = task.lane == IoLane::Background ? 1 : 0;
    detail::WorkerIoExecutorLaneCounters& lane = state_->lanes[index];
    if (!task.valid()) {
        lane.ui.rejected.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    if (lane.ui.stopping.load(std::memory_order_acquire)) {
        lane.ui.rejected.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    const double now = now_seconds(*state_);
    if (!reserve_slot(*state_, index, now)) {
        lane.ui.rejected.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    const CompletionPriority priority = index == 0 ? config_.priority : config_.background_priority;
    const std::shared_ptr<detail::WorkerIoExecutorState> state = state_;
    auto guard = std::make_shared<SlotGuard>(state, index, now);
    auto wrapper = [state, guard = std::move(guard), index, priority, work = std::move(task.work),
                    completion = std::move(task.completion)]() mutable {
        detail::WorkerIoExecutorLaneCounters& worker_lane = state->lanes[index];
        worker_lane.worker.started.fetch_add(1, std::memory_order_relaxed);
        try {
            work();
            worker_lane.worker.completed.fetch_add(1, std::memory_order_relaxed);
        } catch (...) {
            worker_lane.worker.failed.fetch_add(1, std::memory_order_relaxed);
        }
        guard->release();
        if (completion) {
            if (worker_lane.shared.abandoned.load(std::memory_order_acquire)) {
                worker_lane.worker.completions_dropped.fetch_add(1, std::memory_order_relaxed);
            } else if (state->completions == nullptr ||
                       !state->completions->post(priority, std::move(completion))) {
                worker_lane.worker.completions_dropped.fetch_add(1, std::memory_order_relaxed);
            }
        }
    };

    const bool accepted =
        (index == 0 ? interactive_workers_ : background_workers_).post(std::move(wrapper));
    if (!accepted) {
        // The failed handoff destroyed the wrapper and its SlotGuard, releasing the slot.
        lane.ui.rejected.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    lane.ui.posted.fetch_add(1, std::memory_order_relaxed);
    return true;
}

ShutdownOutcome WorkerIoExecutor::shutdown() {
    const std::lock_guard<std::mutex> lock(shutdown_mutex_);
    if (shutdown_started_) {
        return outcome_;
    }
    shutdown_started_ = true;
    state_->lanes[0].ui.stopping.store(true, std::memory_order_release);
    state_->lanes[1].ui.stopping.store(true, std::memory_order_release);

    const double budget = (std::isfinite(config_.shutdown_deadline_seconds) &&
                           config_.shutdown_deadline_seconds > 0.0)
                              ? config_.shutdown_deadline_seconds
                              : 0.0;
    const auto start = std::chrono::steady_clock::now();
    const ShutdownOutcome interactive = interactive_workers_.shutdown_for(budget);
    double remaining = 0.0;
    if (budget > 0.0) {
        const double elapsed =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        remaining = std::max(0.0, budget - elapsed);
    }
    const ShutdownOutcome background = background_workers_.shutdown_for(remaining);

    state_->lanes[0].shared.abandoned.store(interactive == ShutdownOutcome::Abandoned,
                                            std::memory_order_release);
    state_->lanes[1].shared.abandoned.store(background == ShutdownOutcome::Abandoned,
                                            std::memory_order_release);
    outcome_ =
        (interactive == ShutdownOutcome::Abandoned || background == ShutdownOutcome::Abandoned)
            ? ShutdownOutcome::Abandoned
            : ShutdownOutcome::Drained;
    return outcome_;
}

WorkerIoExecutor::Stats WorkerIoExecutor::stats() const {
    Stats result;
    result.interactive = snapshot_lane(*state_, 0);
    result.background = snapshot_lane(*state_, 1);
    result.posted = result.interactive.posted + result.background.posted;
    result.started = result.interactive.started + result.background.started;
    result.completed = result.interactive.completed + result.background.completed;
    result.failed = result.interactive.failed + result.background.failed;
    result.rejected = result.interactive.rejected + result.background.rejected;
    result.in_flight = state_->total.in_flight.load(std::memory_order_relaxed);
    result.peak_in_flight = state_->total.peak_in_flight.load(std::memory_order_relaxed);
    result.completions_dropped =
        result.interactive.completions_dropped + result.background.completions_dropped;
    result.priority_hint_failures =
        result.interactive.priority_hint_failures + result.background.priority_hint_failures;
    const WorkerExecutor::Stats interactive = interactive_workers_.stats();
    const WorkerExecutor::Stats background = background_workers_.stats();
    result.abandoned_workers = interactive.abandoned_workers + background.abandoned_workers;
    result.abandoned_tasks = interactive.abandoned_tasks + background.abandoned_tasks;
    return result;
}

} // namespace tessera::runtime
