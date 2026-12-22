// SPDX-License-Identifier: MIT
//
// Pipeline pre-warm scheduling (ADR-145 decision 4, issue #1860). The first frame creates the
// pipelines it needs synchronously; everything else is queued here and built on the app's
// background I/O lane *after* the first frame presented. Results are collected on the UI thread
// between frames and installed by the caller, so no frame ever waits on a compile.
//
// Properties that matter on the frame path:
//
//   * **One build at a time.** A build is posted only when the previous one finished, so pipeline
//     creation never contends with a UI-thread pipeline during recovery, and a driver pipeline
//     cache is touched by one thread at a time.
//   * **Allocation-free idle.** `collect()` on a frame with nothing ready locks a fixed slot table
//     and returns 0; it allocates nothing. A posted build allocates once (the `std::function`
//     callable), which is a startup cost, not a per-frame one.
//   * **No UI blocking, no detached state.** Work bodies run on the executor; a worker still busy
//     at teardown owns a shared state block, so it can finish bookkeeping after the scheduler is
//     destroyed without touching a dangling object. The *build callable* still borrows its device:
//     drain the executor (bounded, ADR-147) before destroying the device.
//
// A build that returns null is counted `skipped` (an unsupported optional pipeline); one that
// throws is caught at this boundary and counted `failed` (ADR-025), and the queue continues.

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace tessera::appfw {

class PipelinePrewarm {
public:
    using Token = std::uint32_t;
    using Build = std::function<std::unique_ptr<rendering::rhi::Pipeline>()>;
    static constexpr Token kInvalidToken = 0xFFFFFFFFU;

    struct Built {
        Token token = kInvalidToken;
        // Null when the driver refused the pipeline (`failed == false` means "unsupported
        // optional feature", `true` means the build threw).
        std::unique_ptr<rendering::rhi::Pipeline> pipeline;
        bool failed = false;
    };

    static constexpr std::size_t kDefaultCapacity = 16;

    // `executor` is borrowed and must outlive the scheduler (and be drained before the device its
    // builds borrow dies). Capacity is fixed at construction: `add` allocates nothing beyond the
    // moved callable and refuses when full.
    explicit PipelinePrewarm(runtime::IoTaskExecutor& executor,
                             std::size_t capacity = kDefaultCapacity);
    ~PipelinePrewarm();

    PipelinePrewarm(const PipelinePrewarm&) = delete;
    PipelinePrewarm& operator=(const PipelinePrewarm&) = delete;

    // Queues a build and returns its stable token, or nullopt when full or already started.
    [[nodiscard]] std::optional<Token> add(Build build);

    // Called on the UI thread, when the completion queue is drained, after each build finished (not
    // after cancel() or destruction). A caller that collects there installs every pipeline and
    // starts the next build without another presented frame. Set it before starting.
    void set_on_built(std::function<void()> on_built) {
        on_built_ = std::move(on_built);
    }

    // Call once, after the first frame presented and after a pending pipeline cache read finished
    // (`PipelineCacheHost::when_load_finished`): applying the blob replaces the driver cache a
    // build uses. Posts the first build on the background lane.
    // Idempotent; false when already started or cancelled.
    [[nodiscard]] bool start_after_first_frame();

    // UI-thread pump: moves up to `out.size()` finished results out and posts the next queued
    // build. Returns how many results were written. Allocation-free when nothing is ready.
    std::size_t collect(std::span<Built> out);

    // Pipelines not yet collected (queued, in flight or ready). This is the "how many pipelines
    // are pending" an app exposes in diagnostics.
    [[nodiscard]] std::size_t pending() const noexcept;
    [[nodiscard]] std::size_t completed() const noexcept;
    [[nodiscard]] std::size_t failed() const noexcept;
    // Builds that returned null without throwing (an optional pipeline this device cannot make).
    [[nodiscard]] std::size_t skipped() const noexcept;
    // Posts the executor refused (at its bound); retried on the next `collect`.
    [[nodiscard]] std::size_t refused() const noexcept;
    [[nodiscard]] bool started() const noexcept {
        return started_;
    }
    // True while a build body is executing on a worker, even after `cancel()`. Teardown uses this
    // to avoid serializing a driver pipeline cache while a worker is inside `create_pipeline`.
    [[nodiscard]] bool busy() const noexcept;

    // Teardown: drops queued builds and discards results still in flight. The executor may still
    // run an already-posted body; its result is thrown away. Idempotent.
    void cancel() noexcept;

private:
    struct State;
    void post_next();

    std::shared_ptr<State> state_;
    runtime::IoTaskExecutor* executor_ = nullptr;
    std::function<void()> on_built_;
    bool started_ = false;
};

} // namespace tessera::appfw
