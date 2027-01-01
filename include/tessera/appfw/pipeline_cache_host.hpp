// SPDX-License-Identifier: MIT
//
// App-side pipeline cache lifecycle (ADR-145, issue #1860): start the persisted-blob read when the
// device exists, never wait for it, and write the blob back asynchronously when the device is torn
// down. This is the orchestration the RHI and the `CacheStore` helpers deliberately leave out:
//
//   * `start_load()` posts `store.scan()` and the cache lookup on the store's background lane and
//     returns immediately. The first frame runs cold while the read is in flight; when the
//     completion is drained the device applies the blob (a miss, corrupt entry, device rejection
//     or I/O failure is counted and the cold path simply continues).
//   * `write_back()` serializes the device's blob *now* (call it outside the frame hot path) and
//     posts the write on the same lane. `shutdown()` cancels a pending read, schedules the final
//     write, and returns: the executor's bounded shutdown drains it, so teardown never waits for
//     the GPU (`Device::wait_idle()`) and never blocks on a slow disk beyond ADR-147's deadline.
//
// `CacheStore` and `Device` are borrowed and must outlive every completion: destroy the executor
// (which joins or abandons its workers) before the store, the device or the queue the completions
// are delivered through. No allocation happens per frame here; callers only call `pending()` and
// read `counters()` for diagnostics/tests.
//
// Everything is deterministic under `ManualIoExecutor` + `FakeFileSystem`: no clock, thread, sleep
// or random id participates in the state machine.

#pragma once

#include "tessera/appfw/pipeline_cache_store.hpp"
#include "tessera/runtime/async.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>

namespace tessera::appfw {

// Cumulative observability for the app wiring. Every branch the acceptance criteria name has a
// counter, so a test (or a diagnostics panel) asserts behaviour instead of inspecting a log.
struct PipelineCacheCounters {
    std::uint64_t load_scheduled = 0;
    std::uint64_t load_hit = 0;
    std::uint64_t load_miss = 0;
    std::uint64_t load_corrupt = 0;
    std::uint64_t load_rejected = 0;
    std::uint64_t load_failed = 0;
    std::uint64_t write_scheduled = 0;
    std::uint64_t write_stored = 0;
    std::uint64_t write_refused = 0;
    std::uint64_t write_unchanged = 0;
};

class PipelineCacheHost {
public:
    // Neither reference is owned. `device` must answer `device_identity()` and the blob methods.
    PipelineCacheHost(CacheStore& store, tessera::rendering::rhi::Device& device,
                      PipelineCacheContext context);
    ~PipelineCacheHost();

    PipelineCacheHost(const PipelineCacheHost&) = delete;
    PipelineCacheHost& operator=(const PipelineCacheHost&) = delete;

    // Posts the restart scan and the read on the background lane. Idempotent; false when the load
    // was already started or nothing was scheduled (the caller then has no blob to wait for).
    [[nodiscard]] bool start_load();

    // Serializes the current device blob and posts it, unless it equals the blob the load applied
    // (then `write_unchanged` counts it and nothing is posted). False when nothing was posted:
    // unchanged, the
    // device has no cache data or the store refused the put. A successful scheduling is counted
    // once and never repeated unless `write_back()` is called again after the previous write
    // completed (only teardown does, and it is a no-op then).
    [[nodiscard]] bool write_back();

    // Teardown: cancels a pending read (the HAL read observes the token) and schedules the final
    // write if one has not been scheduled. Returns immediately; the caller destroys/drains the
    // executor next. Safe to call more than once.
    void shutdown();

    // Runs `callback` once the read is over: now when none is pending, otherwise on the completion
    // thread right after the blob was applied (or missed). Work that uses the device's pipeline
    // cache from another thread starts here: `Device::load_pipeline_cache()` replaces the driver
    // cache object and must not overlap a pipeline build. One callback is held; a later call
    // replaces it, and `cancel_load()`/`shutdown()` drop it.
    void when_load_finished(std::function<void()> callback);

    // Cancels a pending read without scheduling a write (teardown that must not serialize the blob
    // because a driver build is still in flight). Idempotent.
    void cancel_load();

    [[nodiscard]] bool load_pending() const noexcept {
        return load_state_ == LoadState::Pending;
    }
    [[nodiscard]] bool load_finished() const noexcept {
        return load_state_ == LoadState::Done;
    }
    [[nodiscard]] bool loaded() const noexcept {
        return counters_.load_hit != 0;
    }
    // Outstanding load plus outstanding write; zero once both completions ran (or failed to
    // schedule).
    [[nodiscard]] std::size_t pending() const noexcept;
    [[nodiscard]] PipelineCacheCounters counters() const noexcept {
        return counters_;
    }

private:
    enum class LoadState : std::uint8_t { Idle, Pending, Done };
    enum class WriteState : std::uint8_t { Idle, Pending, Done };

    void on_load(PipelineCacheLoadOutcome outcome);

    CacheStore* store_ = nullptr;
    tessera::rendering::rhi::Device* device_ = nullptr;
    PipelineCacheContext context_;
    PipelineCacheFingerprint on_disk_;
    std::function<void()> load_finished_callback_;
    runtime::CancellationSource load_cancel_;
    runtime::CancellationSource write_cancel_;
    PipelineCacheCounters counters_;
    LoadState load_state_ = LoadState::Idle;
    WriteState write_state_ = WriteState::Idle;
};

} // namespace tessera::appfw
