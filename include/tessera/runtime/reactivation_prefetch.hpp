// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/runtime/io_task_executor.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>

namespace tessera::runtime {

// Prefetches the process's hot asset ranges on a background I/O worker when a window is
// re-activated (issue #1859, ADR-147 decision 4). After a long idle or an occlusion the OS may
// have trimmed or paged out the embedded assets an app is built from; warming the ranges on a
// worker keeps the first post-resume frames from paying those faults one at a time.
//
// Bounds and lifetime, matching the other #1859 async paths:
// - Registrations are bounded: at most `Config::max_ranges` ranges and `Config::max_total_bytes`
//   are kept (a duplicate range is ignored), so an app cannot grow the list without limit.
// - At most one prefetch job is queued or running. A `request()` while one is in flight is
//   coalesced and counted, never posted a second time, so repeated reactivation edges cannot
//   queue a burst behind a slow worker.
// - The job runs on `IoLane::Background`; the executor's own bound may refuse it (`rejected`).
//   `request()` never runs the prefetch inline.
// - `cancel()` (also the destructor) cancels through a `CancellationToken`: a queued job then
//   advises nothing, and a running job stops between ranges. A completion that arrives after the
//   prefetcher was destroyed locks a `weak_ptr` and touches nothing.
//
// The registered ranges are borrowed, not copied: their backing memory must outlive this
// prefetcher (the app's asset bundle and font buffers do, and the owning stack cancels before it
// releases them). A prefetch is invisible: the completion never wakes a frame, because a static
// scene showing nothing new must not present (ADR-019).
class ReactivationPrefetcher {
public:
    struct Config {
        // Ranges kept for prefetch. A registration past the bound is refused.
        std::size_t max_ranges = 16;
        // Total registered bytes. A range that would cross it is refused rather than truncated.
        std::size_t max_total_bytes = 128U * 1024U * 1024U;
    };

    struct Stats {
        std::uint64_t requests = 0;   // request() calls that tried to post
        std::uint64_t coalesced = 0;  // requests dropped because a job was in flight
        std::uint64_t empty = 0;      // requests with no registered range
        std::uint64_t rejected = 0;   // refused by the executor, the bound or cancellation
        std::uint64_t completed = 0;  // jobs whose completion ran
        std::uint64_t prefetched = 0; // ranges the platform advised
        std::uint64_t failed = 0;     // ranges the platform refused
        std::uint64_t cancelled = 0;  // ranges skipped by the cancellation token
        std::uint64_t bytes = 0;      // bytes advised
        std::size_t ranges = 0;       // registered ranges
        bool pending = false;         // a job is queued or running
    };

    // The platform arm; empty means `prefetch_pages`. Returning false counts one failed range.
    // It runs on a worker and must not touch UI state or throw.
    using PrefetchFn = std::function<bool(std::span<const std::byte>)>;

    // `executor` is borrowed and must outlive the prefetcher.
    explicit ReactivationPrefetcher(IoTaskExecutor& executor);
    ReactivationPrefetcher(IoTaskExecutor& executor, Config config, PrefetchFn prefetch = {});
    ~ReactivationPrefetcher();

    ReactivationPrefetcher(const ReactivationPrefetcher&) = delete;
    ReactivationPrefetcher& operator=(const ReactivationPrefetcher&) = delete;
    ReactivationPrefetcher(ReactivationPrefetcher&&) = delete;
    ReactivationPrefetcher& operator=(ReactivationPrefetcher&&) = delete;

    // Registers a range to warm. Runs on the UI thread before any `request()`; false for an empty
    // range, a duplicate, or one past the configured bound.
    [[nodiscard]] bool add_range(std::span<const std::byte> range);

    // Called on the reactivation edge. Posts the registered ranges to the background lane once;
    // false when nothing was posted (empty, already pending, refused or cancelled). May allocate;
    // the caller decides whether a failure is fatal.
    [[nodiscard]] bool request();

    // Cancels queued and running work and refuses later requests (teardown). Idempotent.
    void cancel() noexcept;

    [[nodiscard]] Stats stats() const;

    struct State;

private:
    std::shared_ptr<State> state_;
};

} // namespace tessera::runtime
