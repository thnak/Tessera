// SPDX-License-Identifier: MIT
//
// `CapturePipeline`: the reference realtime-pipeline service (docs/design/compute-dataflow.md
// sections 1, 4.1, 9, 10; docs/specs/media-capture-v1.md). This header is the seam an app
// developer copies: a Windows TensorRT object-detection app implements the same shape - a
// `CaptureBackend` source, a `CaptureStage` compute plug (its TensorRT wrapper), the state /
// metrics / devices observables TSX reads, and fire-and-forget commands whose long-operation
// outcomes arrive through the state observable (the G3 convention: state observation, not small
// results out of band).
//
//     DeviceService (this, an appfw::Service)
//      +-- Source      CaptureBackend (Media Foundation / V4L2 / fake - section 5.2 CPU path)
//      +-- Stage       CaptureStage (CPU reference here; RHI / user library in an app)
//      +-- Rings       bounded SPSC-ish ring capture->compute, LatestMailbox compute->UI
//      +-- Sinks       small observables only (state, metrics, devices, error, level)
//      +-- Control     bounded MPSC command queue, applied between frames (design 4.6)
//
// **Threading (interim, pre-S1).** The pipeline's compute loop runs on one member thread owned
// by the implementation (`std::thread` + condition variable), joined cooperatively in `stop()`;
// the UI thread only posts commands and drains the CompletionQueue. S1's `ServiceThread` is not
// in the tree yet (parallel lane), and `WorkerExecutor` is a job pool, not a life-of-device
// loop - a capture loop blocked on a ring fits neither, so the interim member thread is the
// safer existing primitive. The migration point is marked `thread_loop`: when S1 lands, the
// member thread becomes a `ServiceThread` started in the service's TaskScope and joined via its
// awaitable, with no change to the seam below.
//
// **Permission gate.** The pipeline never opens hardware before `Granted`
// (media-capture-v1 section 7, design 9.1 rule 4). `open()` consults `PermissionService::status()`
// on the UI thread at call time (explicit injected pointer, from `start()`'s legal resolution
// point - never a lookup in a frame) and, when not granted, moves to the matching state without
// touching the back end at all. Contract test 13 proves it with the fake's call counter: zero
// hardware starts under `Denied`.

#pragma once

#include "tessera/appfw/capture_backend.hpp"
#include "tessera/appfw/capture_types.hpp"
#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/lifecycle.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/permission.hpp"
#include "tessera/appfw/progress_watchdog.hpp"
#include "tessera/appfw/service.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

class CaptureBackend;
class CaptureStage;
class FramePool;
class PermissionService;

// Bounded command queue depth (design 4.6): a full queue returns an error value to the caller,
// it never blocks the UI thread.
inline constexpr std::size_t kCaptureCommandQueueDepth = 16;

struct CapturePipelineConfig {
    // Frame pool: slots x bytes per slot, both fixed at construction (design 4.5). The pool must
    // be at least the sum of the ring depths (design 4.3 sizing rule).
    std::size_t pool_capacity = 8;
    std::size_t pool_max_frame_bytes = 1920 * 1080 * 4;
    // Capture->compute ring depth (DropOldest for live preview, design 4.3).
    std::size_t ring_capacity = 4;
    // Metrics publish floor interval (design 6.2: 250 ms default).
    double metrics_min_interval_seconds = 0.25;
    // Command queue depth (design 4.6).
    std::size_t command_queue_depth = kCaptureCommandQueueDepth;
    // BackgroundPolicy::Pause is the camera default (design 9.3): Hidden releases the device.
    bool pause_when_hidden = true;
    // The progress watchdog's name for this pipeline's step loop (heavy-memory-v1 section 7's
    // tail). Empty (the default) disables watchdog registration: when set, the pipeline stamps
    // `note_progress(processed)` after every step with frames and marks itself idle-paused while
    // parked waiting for work, so a wedged stage suspects/cancels through the watchdog instead
    // of looking merely idle. The registration and its cancellation are the composition root's
    // (the pipeline only stamps and pauses; see `set_progress_watchdog`).

    [[nodiscard]] friend bool operator==(const CapturePipelineConfig&,
                                         const CapturePipelineConfig&) = default;
};

// The error observable's value: the code of the last refusal, or empty. Commands are
// fire-and-forget (design 4.6: method returns are limited to scalars; the outcome of a long
// operation arrives through the state observable), so a refused command lands here and in
// `state()` - the LiveHub pattern (live_hub.hpp).
struct CaptureCommandOutcome {
    std::string code; // capture_error_name of the refusal, "" when the last command was accepted

    [[nodiscard]] friend bool operator==(const CaptureCommandOutcome&,
                                         const CaptureCommandOutcome&) = default;
};

class CapturePipeline : public Service {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.capture");

    CapturePipeline() = default;
    ~CapturePipeline() override = default;

    CapturePipeline(const CapturePipeline&) = delete;
    CapturePipeline& operator=(const CapturePipeline&) = delete;

    // --- commands (UI thread, fire-and-forget; refusals land in error()) -----------------------

    // Opens `device_id` at `width`x`height`/`fps`. Returns at once; the outcome is the state
    // observable (Opening -> Ready, or a permission/failure state). A second open while one is in
    // flight is `busy` in `error()`.
    virtual void open(std::string_view device_id, int width, int height, int fps) = 0;
    // Releases the device. Idempotent. No implicit reopen (media-capture-v1 section 8).
    virtual void close() = 0;
    // The gain command (design 4.6): queued and applied between frames, never mid-kernel.
    // Returns false (and notes `queue_full` in `error()`) when the bounded queue is full - it
    // never blocks.
    [[nodiscard]] virtual bool set_gain(float value) = 0;
    // Opens the OS settings page for a permanently denied permission (design 9.1 rule 3). The
    // TSX page shows this button only in the `denied_permanently` state.
    virtual void open_settings() = 0;
    // BackgroundPolicy hook (design 9.3): Hidden -> pause/release the device when
    // `pause_when_hidden`; Active -> stay released until the app calls `open()` again (no
    // implicit reopen, media-capture-v1 section 8).
    virtual void on_app_state(AppState state) = 0;

    // --- stills and recording (media-capture-v1 sections 5, 7) ---------------------------------

    // One still in flight per session; a second returns `busy`. The result arrives through the
    // completion queue. A cancelled call completes with `cancelled` or nothing, never after
    // close (contract test 12).
    virtual void
    capture_still(std::function<void(std::expected<StillResult, CaptureError>)> on_done) = 0;
    virtual void
    start_recording(std::function<void(std::expected<RecordingResult, CaptureError>)> on_done) = 0;
    virtual void stop_recording() = 0;

    // --- observables (design 6.1: small, slow, stable) -----------------------------------------

    [[nodiscard]] virtual Observable<CaptureState>& state() noexcept = 0;
    [[nodiscard]] virtual Observable<CaptureMetrics>& metrics() noexcept = 0;
    [[nodiscard]] virtual Observable<std::vector<DeviceInfo>>& devices() noexcept = 0;
    [[nodiscard]] virtual Observable<CaptureCommandOutcome>& error() noexcept = 0;
    // Coalesced mic level in [0,1] (media-capture-v1 section 6); 0 for a silent device.
    [[nodiscard]] virtual Observable<double>& level() noexcept = 0;

    // --- synchronous queries (UI thread) --------------------------------------------------------

    [[nodiscard]] virtual CaptureStateKind current_state() const noexcept = 0;
    // Re-enumerates the back end into the devices observable. Enumeration never prompts
    // (media-capture-v1 section 3 rule 3); labels are stripped unless camera permission is
    // granted (rule 1). The returned list is a snapshot: a later hot-plug replaces it, never
    // mutates it.
    virtual void refresh_devices() = 0;
    // Test/diagnostic seam: leases currently out of the pool. Zero after a loss, stop or close
    // drain (design 9.2); the leak assertion of the contract suite.
    [[nodiscard]] virtual std::size_t pool_outstanding() const noexcept = 0;
    // Bytes of the last processed frame the CPU stage produced, and whether the last frame was
    // mirrored - the mirror rule's observable evidence (media-capture-v1 section 4).
    [[nodiscard]] virtual bool last_frame_mirrored() const noexcept = 0;
};

// The reference implementation. Owns the back end, the stage, the pool and the compute thread;
// the UI holds only the interface above (design 4.1). `backend` and `stage` are owned;
// `scheduler`, `completions`, `clock` and `permissions` are borrowed and must outlive it.
//
// `permissions` may be null only in a headless test that models "no permission service": then
// the gate reads `NotDetermined` and every open is `needs_permission` - the fail-closed default.
class CapturePipelineService final : public CapturePipeline {
public:
    CapturePipelineService(std::unique_ptr<CaptureBackend> backend,
                           std::unique_ptr<CaptureStage> stage, FramePool& pool,
                           ui::UpdateScheduler& scheduler, runtime::CompletionQueue& completions,
                           runtime::Clock& clock, PermissionService* permissions,
                           CapturePipelineConfig config = {},
                           HeavyBudgetTracker* budget_tracker = nullptr);
    ~CapturePipelineService() override;

    CapturePipelineService(const CapturePipelineService&) = delete;
    CapturePipelineService& operator=(const CapturePipelineService&) = delete;

    // The impl type, defined in src/appfw/capture_pipeline_impl.hpp where the step and thread
    // TUs share one layout. Declared here so `unique_ptr<Impl>` has a complete-type home.
    struct Impl;

    // Service lifecycle. `start` resolves nothing (the PermissionService pointer is injected at
    // construction - the explicit form the design asks for); it starts the compute thread's
    // bookkeeping and enumerates devices. `stop` requests the thread stop, then joins it on the
    // completion queue bounded by the deadline; a thread that misses it is Abandoned and its
    // core stays alive (design 4.2 rule 2, interim thread - see the header comment).
    runtime::Task<ServiceStatus> start(StartContext& ctx) override;
    runtime::Task<void> stop(StopContext& ctx) override;

    void open(std::string_view device_id, int width, int height, int fps) override;
    void close() override;
    [[nodiscard]] bool set_gain(float value) override;
    void open_settings() override;
    void on_app_state(AppState state) override;

    // Context-first coroutine bodies (`runtime::Task`'s promise consumes the leading context;
    // see service.hpp's implementation note). Declared here so the thread TU can define them.
    static runtime::Task<ServiceStatus> run_start(StartContext ctx, CapturePipelineService& self);
    static runtime::Task<void> run_stop(StopContext ctx, CapturePipelineService& self);

    void
    capture_still(std::function<void(std::expected<StillResult, CaptureError>)> on_done) override;
    void start_recording(
        std::function<void(std::expected<RecordingResult, CaptureError>)> on_done) override;
    void stop_recording() override;

    [[nodiscard]] Observable<CaptureState>& state() noexcept override {
        return state_;
    }
    [[nodiscard]] Observable<CaptureMetrics>& metrics() noexcept override {
        return metrics_;
    }
    [[nodiscard]] Observable<std::vector<DeviceInfo>>& devices() noexcept override {
        return devices_;
    }
    [[nodiscard]] Observable<CaptureCommandOutcome>& error() noexcept override {
        return error_;
    }
    [[nodiscard]] Observable<double>& level() noexcept override {
        return level_;
    }

    [[nodiscard]] CaptureStateKind current_state() const noexcept override;
    void refresh_devices() override;
    [[nodiscard]] std::size_t pool_outstanding() const noexcept override;
    [[nodiscard]] bool last_frame_mirrored() const noexcept override;

    // Advances the pipeline by one deterministic step on the calling thread: applies queued
    // commands, polls the back end for one frame (the fake), runs the stage, publishes metrics
    // if the interval elapsed. The compute thread calls this in a loop; a test calls it by hand
    // with a ManualClock, which is what makes the contract suite deterministic with no sleeps.
    // Returns frames processed in this step.
    std::size_t step_once();

    // Hands the pipeline a borrowed progress registration to stamp (heavy-memory-v1 section 7's
    // tail): `step_once` notes progress for every frame it processes, and the compute loop marks
    // the registration idle-paused while it parks waiting for work (a blocked capture thread is
    // not a stalled one). Borrowed: the registration must outlive the pipeline or be cleared
    // (with null) before it dies - the composition root's stop order. Null (the default) keeps
    // today's behaviour exactly. The watchdog's cooperative cancel reaches this pipeline through
    // `request_thread_stop`, its existing stop path (the interim thread has no StopToken yet).
    void set_progress_registration(ProgressRegistration* registration) noexcept;

    // Starts/stops the compute thread (the interim primitive). `start` is called by `start()`;
    // `stop` by `stop()`/close. Exposed for tests that drive the threaded path.
    bool start_thread();
    void request_thread_stop();

    [[nodiscard]] bool thread_running() const noexcept;
    [[nodiscard]] const CapturePipelineConfig& config() const noexcept {
        return config_;
    }
    // Drops every queued frame (the ring only - never the frame being processed): used by the
    // pressure host's trim rung (heavy-memory-v1 section 7). Returns the bytes freed. Idempotent;
    // the leases return to the pool (and to the budget tracker, if one is attached).
    [[nodiscard]] std::uint64_t drop_queued_frames() noexcept;

    // Diagnostics counters (design 4.3): pushed/popped/dropped between rings.
    [[nodiscard]] std::uint64_t ring_pushed() const noexcept;
    [[nodiscard]] std::uint64_t ring_dropped() const noexcept;
    [[nodiscard]] std::uint64_t commands_applied() const noexcept;
    [[nodiscard]] std::uint64_t commands_refused() const noexcept;

private:
    CapturePipelineConfig config_;
    Observable<CaptureState> state_;
    Observable<CaptureMetrics> metrics_;
    Observable<std::vector<DeviceInfo>> devices_;
    Observable<CaptureCommandOutcome> error_;
    Observable<double> level_;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::appfw
