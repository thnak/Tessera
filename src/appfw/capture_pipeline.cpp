// SPDX-License-Identifier: MIT
//
// The service surface of CapturePipelineService (docs/design/compute-dataflow.md sections
// 4.1, 4.6, 6.1; docs/specs/media-capture-v1.md). The step lives in capture_pipeline_step.cpp,
// the thread loop and Service coroutines in capture_pipeline_thread.cpp; this TU owns the
// constructor, the fire-and-forget commands, the still/recording entry points and the queries.

#include "capture_pipeline_impl.hpp"
#include "tessera/appfw/capture_pipeline.hpp"

#include <algorithm>
#include <atomic>
#include <utility>

namespace tessera::appfw {

CapturePipelineService::CapturePipelineService(
    std::unique_ptr<CaptureBackend> backend, std::unique_ptr<CaptureStage> stage, FramePool& pool,
    ui::UpdateScheduler& scheduler, runtime::CompletionQueue& completions, runtime::Clock& clock,
    PermissionService* permissions, CapturePipelineConfig config,
    HeavyBudgetTracker* budget_tracker)
    : config_(config),
      state_(scheduler, CaptureState{CaptureStateKind::Idle, {}, {}}),
      metrics_(scheduler, CaptureMetrics{}),
      devices_(scheduler, std::vector<DeviceInfo>{}),
      error_(scheduler, CaptureCommandOutcome{}),
      level_(scheduler, 0.0),
      impl_(std::make_unique<CapturePipelineService::Impl>(
          std::move(backend), std::move(stage), pool, completions, clock, permissions, config,
          state_, metrics_, devices_, error_, level_, budget_tracker)) {}

CapturePipelineService::~CapturePipelineService() {
    if (impl_ != nullptr) {
        impl_->thread_stop_requested.store(true, std::memory_order_release);
        impl_->notify_work();
        if (impl_->worker.joinable()) {
            impl_->worker.join();
        }
    }
}

void CapturePipelineService::open(std::string_view device_id, int width, int height, int fps) {
    if (width <= 0 || height <= 0 || fps <= 0) {
        impl_->set_error(std::string{capture_error_name(CaptureErrorKind::InvalidArgument)});
        return;
    }
    if (!impl_->enqueue(CapturePipelineService::Impl::Command{
            CapturePipelineService::Impl::CommandKind::Open, std::string(device_id), width, height,
            fps, 0.0F, 0})) {
        impl_->set_error(std::string{capture_error_name(CaptureErrorKind::QueueFull)});
    }
    impl_->notify_work();
}

void CapturePipelineService::close() {
    if (!impl_->enqueue(CapturePipelineService::Impl::Command{
            CapturePipelineService::Impl::CommandKind::Close, {}, 0, 0, 0, 0.0F, 0})) {
        impl_->set_error(std::string{capture_error_name(CaptureErrorKind::QueueFull)});
    }
    impl_->notify_work();
}

bool CapturePipelineService::set_gain(float value) {
    const bool accepted = impl_->enqueue(CapturePipelineService::Impl::Command{
        CapturePipelineService::Impl::CommandKind::SetGain, {}, 0, 0, 0, value, 0});
    if (!accepted) {
        impl_->set_error(std::string{capture_error_name(CaptureErrorKind::QueueFull)});
    }
    impl_->notify_work();
    return accepted;
}

void CapturePipelineService::open_settings() {
    (void)impl_->enqueue(CapturePipelineService::Impl::Command{
        CapturePipelineService::Impl::CommandKind::OpenSettings, {}, 0, 0, 0, 0.0F, 0});
    impl_->notify_work();
}

void CapturePipelineService::on_app_state(AppState state) {
    if (!impl_->config.pause_when_hidden) {
        return;
    }
    if (state == AppState::Hidden || state == AppState::Suspended) {
        close();
    }
    // Returning to Active never reopens implicitly (media-capture-v1 section 8).
}

void CapturePipelineService::capture_still(
    std::function<void(std::expected<StillResult, CaptureError>)> on_done) {
    CaptureStateKind kind = CaptureStateKind::Idle;
    bool busy = false;
    bool stored = false;
    std::function<void(std::expected<StillResult, CaptureError>)> local_done;
    {
        std::lock_guard lock(impl_->pending_mutex);
        busy = impl_->still_in_flight;
        kind = impl_->current_kind_value();
        if (!busy && (kind == CaptureStateKind::Ready || kind == CaptureStateKind::Recording)) {
            impl_->still_in_flight = true;
            impl_->pending_still.emplace(std::move(on_done));
            stored = true;
        } else {
            local_done = std::move(on_done);
        }
    }
    if (busy) {
        auto done = std::move(local_done);
        impl_->completions->post(runtime::CompletionPriority::Visible, [done]() mutable {
            done(std::unexpected(CaptureError{CaptureErrorKind::Busy, "still capture in flight"}));
        });
        return;
    }
    if (!stored && kind != CaptureStateKind::Ready && kind != CaptureStateKind::Recording) {
        auto done = std::move(local_done);
        impl_->completions->post(runtime::CompletionPriority::Visible, [done, kind]() mutable {
            if (detail::capture_permission_blocked(kind)) {
                done(std::unexpected(
                    CaptureError{CaptureErrorKind::PermissionDenied, "permission not granted"}));
            } else {
                done(std::unexpected(
                    CaptureError{CaptureErrorKind::InvalidState, "capture not ready"}));
            }
        });
        return;
    }
    impl_->backend->capture_still([this](std::expected<StillResult, CaptureError> result) {
        std::function<void(std::expected<StillResult, CaptureError>)> done;
        {
            std::lock_guard pending_lock(impl_->pending_mutex);
            impl_->still_in_flight = false;
            done = impl_->pending_still.value_or(nullptr);
            impl_->pending_still.reset();
        }
        if (done) {
            done(std::move(result));
        }
    });
}

void CapturePipelineService::start_recording(
    std::function<void(std::expected<RecordingResult, CaptureError>)> on_done) {
    CaptureStateKind kind = CaptureStateKind::Idle;
    bool already = false;
    bool stored = false;
    std::function<void(std::expected<RecordingResult, CaptureError>)> local_done;
    {
        std::lock_guard lock(impl_->pending_mutex);
        already = impl_->recording;
        kind = impl_->current_kind_value();
        if (!already && kind == CaptureStateKind::Ready) {
            impl_->recording = true;
            impl_->pending_recording.emplace(std::move(on_done));
            stored = true;
        } else {
            local_done = std::move(on_done);
        }
    }
    if (already) {
        auto done = std::move(local_done);
        impl_->completions->post(runtime::CompletionPriority::Visible, [done]() mutable {
            done(std::unexpected(CaptureError{CaptureErrorKind::Busy, "already recording"}));
        });
        return;
    }
    if (!stored && kind != CaptureStateKind::Ready) {
        auto done = std::move(local_done);
        impl_->completions->post(runtime::CompletionPriority::Visible, [done, kind]() mutable {
            if (detail::capture_permission_blocked(kind)) {
                done(std::unexpected(
                    CaptureError{CaptureErrorKind::PermissionDenied, "permission not granted"}));
            } else {
                done(std::unexpected(
                    CaptureError{CaptureErrorKind::InvalidState, "capture not ready"}));
            }
        });
        return;
    }
    // The back end posts its completion; the pipeline forwards it with the stop reason. Never
    // hold pending_mutex across the back-end call: the fake posts (does not run) the completion,
    // but a synchronous back end must not deadlock on the lock.
    const bool started = impl_->backend->start_recording(
        [this](std::expected<RecordingResult, CaptureError> result) {
            std::function<void(std::expected<RecordingResult, CaptureError>)> done;
            std::string reason;
            {
                std::lock_guard pending_lock(impl_->pending_mutex);
                done = impl_->pending_recording.value_or(nullptr);
                impl_->pending_recording.reset();
                impl_->recording = false;
                reason = impl_->pending_recording_reason;
                impl_->pending_recording_reason.clear();
            }
            if (!done) {
                return;
            }
            if (result.has_value()) {
                RecordingResult value = *result;
                if (!reason.empty()) {
                    value.stop_reason = reason;
                }
                // Only an explicit stop returns to Ready. An interruption/device-loss stop
                // keeps the state the event handler set (media-capture-v1 section 9).
                if (reason == "stop") {
                    impl_->set_state_kind_only(CaptureStateKind::Ready);
                }
                done(value);
            } else {
                done(std::unexpected(result.error()));
            }
        });
    if (!started) {
        // Unsupported format is reported at start (media-capture section 7); the back end posts
        // the error completion, so recording is already false once that drains.
        std::lock_guard pending_lock(impl_->pending_mutex);
        impl_->recording = false;
    }
}

void CapturePipelineService::stop_recording() {
    impl_->stop_recording_internal("stop");
}

CaptureStateKind CapturePipelineService::current_state() const noexcept {
    return impl_->current_kind_value();
}

void CapturePipelineService::refresh_devices() {
    impl_->refresh_devices_impl();
}

std::size_t CapturePipelineService::pool_outstanding() const noexcept {
    return impl_->pool != nullptr ? impl_->pool->outstanding() : 0;
}

std::uint64_t CapturePipelineService::drop_queued_frames() noexcept {
    // The pressure host's trim rung (heavy-memory-v1 section 7 rule 3): the ring only. The
    // frame currently being processed was `pop`ed off the ring by `step_once`, so it is not
    // here to be touched - which is the whole of the in-flight rule for this pipeline.
    std::uint64_t freed = 0;
    std::lock_guard lock(impl_->ring_mutex);
    for (std::size_t index = 0; index < impl_->ring_capacity; ++index) {
        FrameLease& lease = impl_->ring[index];
        if (!lease.valid()) {
            continue;
        }
        freed += static_cast<std::uint64_t>(lease.pixels().size());
        impl_->return_lease(lease);
        ++impl_->dropped_count;
    }
    impl_->ring_count = 0;
    impl_->ring_head = 0;
    return freed;
}

bool CapturePipelineService::last_frame_mirrored() const noexcept {
    return impl_->last_mirrored.load(std::memory_order_acquire);
}

std::uint64_t CapturePipelineService::ring_pushed() const noexcept {
    return impl_->pushed_count.load(std::memory_order_acquire);
}

std::uint64_t CapturePipelineService::ring_dropped() const noexcept {
    return impl_->dropped_count.load(std::memory_order_acquire);
}

std::uint64_t CapturePipelineService::commands_applied() const noexcept {
    std::lock_guard lock(impl_->command_mutex);
    return impl_->commands_applied_count;
}

std::uint64_t CapturePipelineService::commands_refused() const noexcept {
    std::lock_guard lock(impl_->command_mutex);
    return impl_->commands_refused_count;
}

void CapturePipelineService::set_progress_registration(
    ProgressRegistration* registration) noexcept {
    impl_->progress_registration = registration;
}

std::size_t CapturePipelineService::step_once() {
    CapturePipelineService::Impl& impl = *impl_;
    // Commands between frames (design 4.6): apply everything queued, then poll one frame.
    impl.apply_commands();
    std::size_t processed = 0;
    if (impl.backend == nullptr) {
        impl.publish_metrics_if_due();
        return 0;
    }
    // Poll one frame through the seam, then pending hardware events: interruption/loss are
    // values on the compute thread (design 9.2), and the fake scripts them *at* a sequence -
    // so the event must be observed after that sequence's frame was attempted, not before.
    // A callback back end returns nullopt here (it pushes from its OS thread through the
    // same sink); the fake fills its pattern and pushes. The scratch buffer is sized once to
    // the pool's slot size, never allocated per frame.
    const std::size_t want = impl.pool != nullptr ? impl.pool->max_frame_bytes() : 0;
    if (want > 0 && impl.scratch.size() < want) {
        impl.scratch.assign(want, std::uint8_t{0});
    }
    if (!impl.scratch.empty()) {
        (void)impl.backend->poll_frame(std::span<std::uint8_t>(impl.scratch.data(), want));
    }
    if (auto event = impl.backend->poll_event()) {
        impl.on_backend_event(*event);
    }
    while (auto lease = impl.pop_frame()) {
        // The popped ring lease's charge transfers to `processing_charge_bytes` (it left the ring
        // without returning to the pool yet) and is released at the iteration's end, exactly
        // once, on every path out. The output lease is charged below before the pool is asked
        // and returns its charge with itself; it is not re-charged as the input lease's
        // continuation, which would double-charge the same slot and leak the charge on the
        // pool-refusal path (zero outstanding leases at clean stop is the asserting invariant).
        impl.processing_charge_bytes = lease->pixels().size();
        // Charge the output lease before the pool is asked, exactly as on_frame charges a ring
        // lease: a refusal here leaves nothing to refund for the output (never charged), and the
        // popped lease's own charge returns below.
        if (!impl.try_charge_lease(lease->pixels().size())) {
            impl.set_error(std::string{capture_error_name(CaptureErrorKind::BudgetExceeded)});
            impl.release_lease_budget(impl.processing_charge_bytes);
            impl.processing_charge_bytes = 0;
            ++impl.dropped_count;
            continue;
        }
        auto acquired_out = impl.pool->acquire(lease->pixels().size(), lease->meta());
        if (!acquired_out.has_value()) {
            // The pool refused after a successful output charge: refund that charge, then the
            // popped lease's charge. Both balance; neither is released twice.
            impl.release_lease_budget(lease->pixels().size());
            impl.release_lease_budget(impl.processing_charge_bytes);
            impl.processing_charge_bytes = 0;
            ++impl.dropped_count;
            continue;
        }
        FrameLease out_lease = std::move(*acquired_out);
        const double started = impl.clock->now_seconds();
        auto result =
            impl.stage != nullptr
                ? impl.stage->process(lease->view(), out_lease.view(), impl.current_gain)
                : std::unexpected(CaptureError{CaptureErrorKind::StageFailed, "no stage"});
        const double finished = impl.clock->now_seconds();
        impl.last_latency_ms.store((finished - started) * 1000.0, std::memory_order_release);
        impl.last_mirrored.store((lease->meta().flags & kFrameMirrored) != 0 ||
                                     (out_lease.meta().flags & kFrameMirrored) != 0,
                                 std::memory_order_release);
        if (!result.has_value()) {
            impl.set_state(CaptureStateKind::StageFailed, result.error().detail,
                           impl.backend_open_config.device_id);
            impl.set_error(std::string{capture_error_name(result.error().kind)});
            // The output lease returns with its charge; the popped lease's charge returns on
            // its scope end just below. The tracker is balanced even on the failure exit.
            impl.return_lease(out_lease);
            impl.release_lease_budget(impl.processing_charge_bytes);
            impl.processing_charge_bytes = 0;
            break;
        }
        ++impl.frames_out_count;
        ++processed;
        // The output lease returns to the pool here (its scope ends). The surface path (S3)
        // holds it until the submission completes; the counters are this slice's evidence. Its
        // budget charge returns with it, and the popped input's charge on its own scope end just
        // below - one release per charge, exactly once per frame.
        impl.return_lease(out_lease);
        impl.release_lease_budget(impl.processing_charge_bytes);
        impl.processing_charge_bytes = 0;
    }
    impl.publish_metrics_if_due();
    // Progress stamp (heavy-memory-v1 section 7's tail): every frame this step processed is
    // progress the watchdog's ladder measures silence against. Two relaxed atomic adds on the
    // compute thread; a step that processed nothing stamps nothing, which is exactly the
    // silence a wedged stage produces (the loop's idle-pause covers "nothing to do" - see
    // `thread_loop`).
    if (impl.progress_registration != nullptr && processed > 0) {
        impl.progress_registration->note_progress(static_cast<std::uint64_t>(processed));
    }
    return processed;
}

bool CapturePipelineService::thread_running() const noexcept {
    return impl_->thread_running_flag.load(std::memory_order_acquire);
}

} // namespace tessera::appfw
