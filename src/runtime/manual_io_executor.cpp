// SPDX-License-Identifier: MIT

#include "tessera/runtime/manual_io_executor.hpp"

#include <stdexcept>

namespace tessera::runtime {

ManualIoExecutor::ManualIoExecutor(std::size_t capacity, std::size_t background_capacity)
    : capacity_{capacity, background_capacity == 0 ? capacity : background_capacity} {
    if (capacity_[0] == 0 || capacity_[1] == 0) {
        throw std::invalid_argument("manual io executor capacity must be greater than zero");
    }
}

std::size_t ManualIoExecutor::capacity() const noexcept {
    return capacity_[0] + capacity_[1];
}

std::size_t ManualIoExecutor::capacity(IoLane lane) const noexcept {
    return capacity_[lane_index(lane)];
}

bool ManualIoExecutor::post(IoTask task) {
    const std::size_t index = lane_index(task.lane);
    IoLaneStats& lane = index == 0 ? stats_.interactive : stats_.background;
    if (!task.valid() || work_[index].size() >= capacity_[index]) {
        ++stats_.rejected;
        ++lane.rejected;
        return false;
    }
    work_[index].push_back(Pending{std::move(task.work), std::move(task.completion)});
    ++stats_.posted;
    ++lane.posted;
    if (work_[index].size() > lane.peak_in_flight) {
        lane.peak_in_flight = work_[index].size();
    }
    return true;
}

bool ManualIoExecutor::run_one() {
    const std::size_t index = !work_[0].empty() ? 0 : 1;
    if (work_[index].empty()) {
        return false;
    }
    Pending pending = std::move(work_[index].front());
    work_[index].pop_front();
    IoLaneStats& lane = index == 0 ? stats_.interactive : stats_.background;
    ++lane.started;
    bool succeeded = true;
    try {
        pending.work();
    } catch (...) {
        succeeded = false;
    }
    if (succeeded) {
        ++stats_.executed;
        ++lane.completed;
    } else {
        ++stats_.failed;
        ++lane.failed;
    }
    // The completion exists only after the body ran, whichever way it ended; a failed body's
    // completion is what reports the failure to the UI thread.
    if (pending.completion) {
        completions_.push_back(std::move(pending.completion));
    }
    return true;
}

bool ManualIoExecutor::run_completion_one() {
    if (completions_.empty()) {
        return false;
    }
    std::function<void()> completion = std::move(completions_.front());
    completions_.pop_front();
    ++stats_.completions;
    completion();
    return true;
}

std::size_t ManualIoExecutor::run(std::size_t budget) {
    std::size_t executed = 0;
    while (executed < budget && run_one()) {
        ++executed;
    }
    return executed;
}

std::size_t ManualIoExecutor::run_completions(std::size_t budget) {
    std::size_t executed = 0;
    while (executed < budget && run_completion_one()) {
        ++executed;
    }
    return executed;
}

std::size_t ManualIoExecutor::clear() {
    const std::size_t discarded = work_[0].size() + work_[1].size() + completions_.size();
    work_[0].clear();
    work_[1].clear();
    completions_.clear();
    return discarded;
}

ManualIoExecutor::Stats ManualIoExecutor::stats() const noexcept {
    Stats result = stats_;
    result.interactive.in_flight = work_[0].size();
    result.background.in_flight = work_[1].size();
    result.interactive.capacity = capacity_[0];
    result.background.capacity = capacity_[1];
    return result;
}

} // namespace tessera::runtime
