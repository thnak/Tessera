// SPDX-License-Identifier: MIT
//
// Tracks the post time of each admitted task in one I/O lane so `health()` can report the age of
// the oldest pending operation (issue #1859, ADR-147 decision 5). A lane admits at most its
// configured in-flight bound, so the backing vector is reserved once and never grows; `finished`
// removes the specific task's stamp (completions can arrive out of order), which is why the lane
// scans rather than popping the front.
//
// The tracker is used by the production `WorkerIoExecutor`: `began` runs on the posting thread and
// `finished` on a worker, so each lane has its own mutex. `snapshot` runs on whichever thread asks
// for health and takes the same lock briefly.

#pragma once

#include "tessera/runtime/io_health.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <algorithm>
#include <cstddef>
#include <mutex>
#include <vector>

namespace tessera::runtime::detail {

class IoHealthTracker {
public:
    IoHealthTracker() = default;
    IoHealthTracker(const IoHealthTracker&) = delete;
    IoHealthTracker& operator=(const IoHealthTracker&) = delete;

    void configure(std::size_t interactive_capacity, std::size_t background_capacity) {
        {
            const std::lock_guard<std::mutex> lock(lanes_[0].mutex);
            lanes_[0].posted_at.reserve(interactive_capacity);
        }
        {
            const std::lock_guard<std::mutex> lock(lanes_[1].mutex);
            lanes_[1].posted_at.reserve(background_capacity);
        }
    }

    void began(IoLane lane, double now) {
        Lane& target = lanes_[lane_index(lane)];
        const std::lock_guard<std::mutex> lock(target.mutex);
        target.posted_at.push_back(now);
    }

    void finished(IoLane lane, double posted_at) {
        Lane& target = lanes_[lane_index(lane)];
        const std::lock_guard<std::mutex> lock(target.mutex);
        const auto match = std::find(target.posted_at.begin(), target.posted_at.end(), posted_at);
        if (match != target.posted_at.end()) {
            target.posted_at.erase(match);
        }
    }

    [[nodiscard]] IoLaneHealth snapshot(IoLane lane, std::size_t capacity, double now,
                                        const IoCongestionThresholds& thresholds) const {
        const Lane& target = lanes_[lane_index(lane)];
        const std::lock_guard<std::mutex> lock(target.mutex);
        IoLaneHealth result;
        result.pending = target.posted_at.size();
        if (!target.posted_at.empty()) {
            const double oldest =
                *std::min_element(target.posted_at.begin(), target.posted_at.end());
            const double age = now - oldest;
            result.oldest_age_seconds = std::isfinite(age) && age > 0.0 ? age : 0.0;
        }
        result.congestion =
            classify_io_congestion(result.pending, capacity, result.oldest_age_seconds, thresholds);
        return result;
    }

private:
    static constexpr std::size_t lane_index(IoLane lane) noexcept {
        return static_cast<std::size_t>(lane);
    }

    struct Lane {
        mutable std::mutex mutex;
        std::vector<double> posted_at;
    };

    Lane lanes_[2];
};

} // namespace tessera::runtime::detail
