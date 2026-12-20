// SPDX-License-Identifier: MIT

#include "tessera/runtime/async.hpp"
#include "tessera/runtime/page_prefetch.hpp"
#include "tessera/runtime/reactivation_prefetch.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace tessera::runtime {

struct ReactivationPrefetcher::State {
    struct Job {
        std::vector<std::span<const std::byte>> ranges;
        // Written by the worker, read by the completion (the completion queue orders them).
        std::uint64_t prefetched = 0;
        std::uint64_t failed = 0;
        std::uint64_t cancelled = 0;
        std::uint64_t bytes = 0;
    };

    State(IoTaskExecutor& executor_, Config config_, PrefetchFn prefetch_)
        : executor(&executor_),
          config(config_),
          prefetch(std::move(prefetch_)) {
        if (config.max_ranges == 0) {
            config.max_ranges = 1;
        }
        if (!prefetch) {
            prefetch = &prefetch_pages;
        }
    }

    void finish(const std::shared_ptr<Job>& job) noexcept {
        pending = false;
        ++counts.completed;
        counts.prefetched += job->prefetched;
        counts.failed += job->failed;
        counts.cancelled += job->cancelled;
        counts.bytes += job->bytes;
    }

    IoTaskExecutor* executor = nullptr;
    Config config;
    PrefetchFn prefetch;
    CancellationSource cancel;
    // UI-thread only: the registered ranges, borrowed from their owners.
    std::vector<std::span<const std::byte>> ranges;
    std::size_t total_bytes = 0;
    bool pending = false;
    bool cancelled = false;
    Stats counts;
};

ReactivationPrefetcher::ReactivationPrefetcher(IoTaskExecutor& executor)
    : ReactivationPrefetcher(executor, Config{}, PrefetchFn{}) {}

ReactivationPrefetcher::ReactivationPrefetcher(IoTaskExecutor& executor, Config config,
                                               PrefetchFn prefetch)
    : state_(std::make_shared<State>(executor, config, std::move(prefetch))) {}

ReactivationPrefetcher::~ReactivationPrefetcher() {
    cancel();
}

bool ReactivationPrefetcher::add_range(std::span<const std::byte> range) {
    State& state = *state_;
    if (state.cancelled || range.empty()) {
        ++state.counts.rejected;
        return false;
    }
    if (state.ranges.size() >= state.config.max_ranges ||
        range.size() > state.config.max_total_bytes - state.total_bytes) {
        ++state.counts.rejected;
        return false;
    }
    // A range registered twice (the same asset handed in by two stacks) is one prefetch, not two.
    const bool duplicate = std::any_of(
        state.ranges.begin(), state.ranges.end(), [range](std::span<const std::byte> known) {
            return known.data() == range.data() && known.size() == range.size();
        });
    if (duplicate) {
        ++state.counts.rejected;
        return false;
    }
    state.ranges.push_back(range);
    state.total_bytes += range.size();
    return true;
}

bool ReactivationPrefetcher::request() {
    State& state = *state_;
    if (state.cancelled) {
        ++state.counts.rejected;
        return false;
    }
    if (state.ranges.empty()) {
        ++state.counts.empty;
        return false;
    }
    if (state.pending) {
        ++state.counts.coalesced;
        return false;
    }

    auto job = std::make_shared<State::Job>();
    job->ranges = state.ranges;
    // The worker owns a copy of the function and the job; it never dereferences `this`.
    PrefetchFn prefetch = state.prefetch;
    const CancellationToken token = state.cancel.token();
    ++state.counts.requests;
    state.pending = true;

    IoTask task;
    task.lane = IoLane::Background;
    task.work = [job, prefetch = std::move(prefetch), token]() {
        for (const std::span<const std::byte> range : job->ranges) {
            if (token.cancelled()) {
                ++job->cancelled;
                break;
            }
            if (prefetch(range)) {
                ++job->prefetched;
                job->bytes += range.size();
            } else {
                ++job->failed;
            }
        }
    };
    std::weak_ptr<State> weak = state_;
    task.completion = [weak, job]() {
        if (const std::shared_ptr<State> live = weak.lock()) {
            live->finish(job);
        }
        // The prefetcher is gone: statistics and the pending flag are not touched.
    };
    if (!state.executor->post(std::move(task))) {
        state.pending = false;
        ++state.counts.rejected;
        return false;
    }
    return true;
}

void ReactivationPrefetcher::cancel() noexcept {
    if (state_ == nullptr) {
        return;
    }
    State& state = *state_;
    if (state.cancelled) {
        return;
    }
    state.cancelled = true;
    // No new job can be posted, so the flag is accurate now; a queued or running job still reports
    // its skipped ranges through its own completion.
    state.pending = false;
    state.cancel.cancel(CancelReason::Shutdown);
}

ReactivationPrefetcher::Stats ReactivationPrefetcher::stats() const {
    Stats out = state_->counts;
    out.ranges = state_->ranges.size();
    out.pending = state_->pending;
    return out;
}

} // namespace tessera::runtime
