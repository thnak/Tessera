// SPDX-License-Identifier: MIT
//
// The pipeline core shared by capture_pipeline.cpp (the step) and capture_pipeline_thread.cpp
// (the loop). One definition, private to the module - the pimpl's layout has to be visible to
// both TUs, so it lives here rather than in capture_pipeline.cpp. Not installed: nothing
// outside src/appfw includes it.

#pragma once

#include "tessera/appfw/capture_backend.hpp"
#include "tessera/appfw/capture_pipeline.hpp"
#include "tessera/appfw/capture_pool.hpp"
#include "tessera/appfw/capture_stage.hpp"
#include "tessera/appfw/permission_service.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace tessera::appfw {

namespace detail {

[[nodiscard]] inline bool capture_permission_blocked(CaptureStateKind kind) noexcept {
    return kind == CaptureStateKind::NeedsPermission || kind == CaptureStateKind::Denied ||
           kind == CaptureStateKind::DeniedPermanently || kind == CaptureStateKind::Restricted;
}

[[nodiscard]] inline std::size_t capture_ring_index(std::size_t value,
                                                    std::size_t capacity) noexcept {
    return capacity == 0 ? 0 : value % capacity;
}

} // namespace detail

struct CapturePipelineService::Impl {
    enum class CommandKind : std::uint8_t { Open, Close, SetGain, OpenSettings, SetRotation };

    struct Command {
        CommandKind kind = CommandKind::SetGain;
        std::string device_id;
        int width = 0;
        int height = 0;
        int fps = 0;
        float gain = 1.0F;
        std::uint32_t rotation = 0;
    };

    Impl(std::unique_ptr<CaptureBackend> backend_in, std::unique_ptr<CaptureStage> stage_in,
         FramePool& pool_in, runtime::CompletionQueue& completions_in, runtime::Clock& clock_in,
         PermissionService* permissions_in, CapturePipelineConfig config_in,
         Observable<CaptureState>& state_obs_in, Observable<CaptureMetrics>& metrics_obs_in,
         Observable<std::vector<DeviceInfo>>& devices_obs_in,
         Observable<CaptureCommandOutcome>& error_obs_in, Observable<double>& level_obs_in)
        : backend(std::move(backend_in)),
          stage(std::move(stage_in)),
          pool(&pool_in),
          completions(&completions_in),
          clock(&clock_in),
          permissions(permissions_in),
          config(std::move(config_in)),
          state_obs(&state_obs_in),
          metrics_obs(&metrics_obs_in),
          devices_obs(&devices_obs_in),
          error_obs(&error_obs_in),
          level_obs(&level_obs_in),
          ring_capacity(std::max<std::size_t>(config.ring_capacity, 2)),
          command_capacity(std::max<std::size_t>(config.command_queue_depth, 1)) {
        ring.resize(ring_capacity);
        commands.reserve(command_capacity);
    }

    // --- permission gate -----------------------------------------------------------------------

    [[nodiscard]] PermissionState camera_permission() const {
        if (permissions == nullptr) {
            return PermissionState::NotDetermined; // fail closed: never open without a service
        }
        return permissions->status(Permission::Camera);
    }

    [[nodiscard]] CaptureStateKind blocked_state() const {
        switch (camera_permission()) {
        case PermissionState::Granted:
            return CaptureStateKind::Ready; // sentinel: not blocked
        case PermissionState::NotDetermined:
            return CaptureStateKind::NeedsPermission;
        case PermissionState::Denied:
            return CaptureStateKind::Denied;
        case PermissionState::PermanentlyDenied:
            return CaptureStateKind::DeniedPermanently;
        case PermissionState::Restricted:
            return CaptureStateKind::Restricted;
        case PermissionState::Unknown:
            return CaptureStateKind::NeedsPermission;
        }
        return CaptureStateKind::NeedsPermission;
    }

    [[nodiscard]] bool enumerate_with_labels() const {
        return permissions != nullptr &&
               permissions->status(Permission::Camera) == PermissionState::Granted;
    }

    // --- state / error observables (UI thread only calls these) --------------------------------

    void set_state(CaptureStateKind kind, std::string error_text, std::string device) {
        std::lock_guard lock(state_mutex);
        current_kind = kind;
        mutex_state.error = std::move(error_text);
        mutex_state.device = std::move(device);
        mutex_state.kind = kind;
        state_obs->set(CaptureState{kind, mutex_state.error, mutex_state.device});
    }

    void set_error(std::string code) {
        std::lock_guard lock(state_mutex);
        last_error = code;
        error_obs->set(CaptureCommandOutcome{code});
    }

    void set_state_kind_only(CaptureStateKind kind) {
        std::lock_guard lock(state_mutex);
        current_kind = kind;
        mutex_state.kind = kind;
        state_obs->set(CaptureState{kind, mutex_state.error, mutex_state.device});
    }

    [[nodiscard]] CaptureStateKind current_kind_value() const {
        std::lock_guard lock(state_mutex);
        return current_kind;
    }

    // --- command queue (design 4.6) ------------------------------------------------------------

    [[nodiscard]] bool enqueue(Command command) {
        std::lock_guard lock(command_mutex);
        if (commands.size() >= command_capacity) {
            ++commands_refused_count;
            return false;
        }
        commands.push_back(std::move(command));
        return true;
    }

    void apply_commands();

    void apply_open(const Command& command);
    void apply_close();
    void on_open_done(std::expected<void, CaptureError> result);
    void on_backend_event(CaptureEvent event);

    [[nodiscard]] bool facing_is_front(std::string_view device_id) const;

    // --- device loss drain (design 9.2) ---------------------------------------------------------

    void drain_ring() {
        std::lock_guard lock(ring_mutex);
        for (FrameLease& lease : ring) {
            lease.release();
        }
        ring_head = 0;
        ring_count = 0;
    }

    void fail_pending_still(const CaptureError& error) {
        std::function<void(std::expected<StillResult, CaptureError>)> done;
        {
            std::lock_guard lock(pending_mutex);
            done = std::move(pending_still.value_or(nullptr));
            pending_still.reset();
            still_in_flight = false;
        }
        if (done) {
            done(std::unexpected(error));
        }
    }

    void stop_recording_internal(std::string_view reason);

    // --- frame path (compute thread) -------------------------------------------------------------

    [[nodiscard]] bool on_frame(FrameMeta meta, std::span<const std::uint8_t> pixels);

    [[nodiscard]] std::optional<FrameLease> pop_frame() {
        std::lock_guard lock(ring_mutex);
        if (ring_count == 0) {
            return std::nullopt;
        }
        FrameLease lease = std::move(ring[ring_head]);
        ring_head = detail::capture_ring_index(ring_head + 1, ring_capacity);
        --ring_count;
        ++popped_count;
        return lease;
    }

    // --- metrics publisher (design 6.2, interim hand-rolled coalescing) -------------------------

    void publish_metrics_if_due();

    // --- devices
    // -----------------------------------------------------------------------------------

    void refresh_devices_impl();

    // --- thread loop (interim; capture_pipeline_thread.cpp) -------------------------------------

    void thread_loop();
    void notify_work() {
        {
            std::lock_guard lock(work_mutex);
        }
        work_cv.notify_all();
    }

    std::unique_ptr<CaptureBackend> backend;
    std::unique_ptr<CaptureStage> stage;
    FramePool* pool = nullptr;
    runtime::CompletionQueue* completions = nullptr;
    runtime::Clock* clock = nullptr;
    PermissionService* permissions = nullptr;
    CapturePipelineConfig config;

    Observable<CaptureState>* state_obs = nullptr;
    Observable<CaptureMetrics>* metrics_obs = nullptr;
    Observable<std::vector<DeviceInfo>>* devices_obs = nullptr;
    Observable<CaptureCommandOutcome>* error_obs = nullptr;
    Observable<double>* level_obs = nullptr;

    CaptureOpenConfig backend_open_config;
    float current_gain = 1.0F;
    std::uint32_t rotation_degrees = 0;

    // SPSC-ish ring capture->compute. Mutex-guarded because the producer is the back end's
    // thread (callback) and the consumer is the compute thread; S1's SpscRing replaces the
    // lock, not the shape. DropOldest for live preview (design 4.3).
    std::vector<FrameLease> ring;
    std::size_t ring_capacity = 4;
    std::size_t ring_head = 0;
    std::size_t ring_count = 0;
    mutable std::mutex ring_mutex;

    std::vector<Command> commands;
    std::size_t command_capacity = kCaptureCommandQueueDepth;
    mutable std::mutex command_mutex;

    mutable std::mutex state_mutex;
    CaptureState mutex_state;
    CaptureStateKind current_kind = CaptureStateKind::Idle;
    std::string last_error;

    std::mutex pending_mutex;
    std::optional<std::function<void(std::expected<StillResult, CaptureError>)>> pending_still;
    std::optional<std::function<void(std::expected<RecordingResult, CaptureError>)>>
        pending_recording;
    std::string pending_recording_reason;
    bool recording = false;
    bool still_in_flight = false;

    std::atomic<std::uint64_t> frames_in_count{0};
    std::atomic<std::uint64_t> frames_out_count{0};
    std::atomic<std::uint64_t> dropped_count{0};
    std::atomic<std::uint64_t> pushed_count{0};
    std::atomic<std::uint64_t> popped_count{0};
    std::atomic<double> last_latency_ms{0.0};
    std::atomic<bool> last_mirrored{false};

    std::uint64_t commands_applied_count = 0;
    std::uint64_t commands_refused_count = 0;

    double last_publish_seconds = -1.0;
    double metrics_window_start = 0.0;
    std::uint64_t last_published_out = 0;

    // Interim compute thread (member thread; S1 ServiceThread migration point).
    std::thread worker;
    std::mutex work_mutex;
    std::condition_variable work_cv;
    bool thread_started = false;
    std::atomic<bool> thread_stop_requested{false};
    std::atomic<bool> thread_running_flag{false};

    // Poll scratch, sized once to the pool's slot size (never per frame).
    std::vector<std::uint8_t> scratch;

    CapturePipelineService* owner_service = nullptr;
};

} // namespace tessera::appfw
