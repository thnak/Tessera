// SPDX-License-Identifier: MIT
//
// The per-step half of the pipeline: commands between frames, the permission-gated open, the
// ring, the stage call and the metrics publish (design 4.3-4.6, 6.2, 9.2). capture_pipeline.cpp
// is the service surface; capture_pipeline_thread.cpp owns when steps happen.
//
// Budget charging (heavy-memory-v1 sections 4-5, Stage 2) lives here because the lease returns
// live here: every `FrameLease::release()`/`return_lease` in this TU and in capture_pipeline.cpp
// is paired with exactly one `release_lease_budget` for the same slot size, and the charges are
// taken in `on_frame` before the pool is asked. A lease that leaves the pool without a paired
// release shows up as a tracker counter that refuses to reach zero - the leak assertion.

#include "capture_pipeline_impl.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::appfw {

bool CapturePipelineService::Impl::try_charge_lease(std::size_t bytes) noexcept {
    if (budget_tracker == nullptr) {
        return true;
    }
    const std::uint64_t amount = static_cast<std::uint64_t>(bytes);
    if (amount == 0) {
        return false;
    }
    // Leases first: a slot-count refusal leaves the byte fields untouched. A byte refusal after
    // a lease charge refunds the lease, so a failed charge leaves the tracker exactly as found
    // (one refusal counted, by the byte reserve that refused).
    if (!budget_tracker->reserve(HeavyBudgetField::Leases, 1).has_value()) {
        return false;
    }
    if (!budget_tracker->reserve(HeavyBudgetField::CpuArenaBytes, amount).has_value()) {
        const auto refunded = budget_tracker->release(HeavyBudgetField::Leases, 1);
        if (!refunded.has_value()) {
            return false;
        }
        return false;
    }
    return true;
}

void CapturePipelineService::Impl::release_lease_budget(std::size_t bytes) noexcept {
    if (budget_tracker == nullptr || bytes == 0) {
        return;
    }
    // Paired with a successful reserve by construction (try_charge_lease), so a refusal here
    // means the tracker was mutated out from under the pipeline; the lease has already
    // returned to the pool either way and every caller pairs exactly once, so an unexpected
    // refusal is a programming error the tests' live==outstanding assertions will catch.
    const auto byte_result =
        budget_tracker->release(HeavyBudgetField::CpuArenaBytes, static_cast<std::uint64_t>(bytes));
    const auto lease_result = budget_tracker->release(HeavyBudgetField::Leases, 1);
    if (!byte_result.has_value() || !lease_result.has_value()) {
        return;
    }
}

void CapturePipelineService::Impl::return_lease(FrameLease& lease) noexcept {
    if (!lease.valid()) {
        return;
    }
    const std::size_t bytes = lease.pixels().size();
    lease.release();
    release_lease_budget(bytes);
}

void CapturePipelineService::Impl::apply_commands() {
    std::vector<Command> pending;
    {
        std::lock_guard lock(command_mutex);
        pending = std::move(commands);
        commands.clear();
    }
    for (const Command& command : pending) {
        ++commands_applied_count;
        switch (command.kind) {
        case CommandKind::Open:
            apply_open(command);
            break;
        case CommandKind::Close:
            apply_close();
            break;
        case CommandKind::SetGain:
            current_gain = command.gain;
            break;
        case CommandKind::OpenSettings:
            // No OS settings page in this slice: the state observable already carries
            // denied_permanently, which is the TSX trigger. Recorded, never a prompt.
            break;
        case CommandKind::SetRotation:
            rotation_degrees = command.rotation;
            backend_open_config.rotation = command.rotation;
            break;
        }
    }
    notify_work();
}

void CapturePipelineService::Impl::apply_open(const Command& command) {
    const PermissionState permission = camera_permission();
    if (permission != PermissionState::Granted) {
        // Contract test 13: no hardware is touched before Granted. The back end's start()
        // is never called on this path, which the fake's call counter proves.
        const CaptureStateKind blocked = blocked_state();
        set_state(blocked, std::string{capture_error_name(CaptureErrorKind::PermissionDenied)},
                  command.device_id);
        set_error(std::string{capture_error_name(CaptureErrorKind::PermissionDenied)});
        return;
    }
    if (backend == nullptr || stage == nullptr) {
        set_error(std::string{capture_error_name(CaptureErrorKind::StageFailed)});
        return;
    }
    CaptureOpenConfig open_config;
    open_config.device_id = command.device_id;
    open_config.width = command.width;
    open_config.height = command.height;
    open_config.fps = command.fps;
    open_config.format = kFormatRgba8;
    open_config.rotation = rotation_degrees;
    open_config.mirror = facing_is_front(command.device_id);
    backend_open_config = open_config;
    set_state(CaptureStateKind::Opening, {}, command.device_id);
    auto on_done = [this](std::expected<void, CaptureError> result) { on_open_done(result); };
    auto on_event = [this](CaptureEvent event) { on_backend_event(event); };
    (void)backend->start(
        open_config,
        [this](FrameMeta meta, std::span<const std::uint8_t> px) { return on_frame(meta, px); },
        on_event, on_done);
}

bool CapturePipelineService::Impl::facing_is_front(std::string_view device_id) const {
    if (backend == nullptr) {
        return false;
    }
    auto listed = backend->list_devices(enumerate_with_labels());
    if (!listed.has_value()) {
        return false;
    }
    for (const DeviceInfo& info : *listed) {
        if (info.id == device_id) {
            return info.facing == Facing::Front;
        }
    }
    return false;
}

void CapturePipelineService::Impl::on_open_done(std::expected<void, CaptureError> result) {
    if (!result.has_value()) {
        set_state(CaptureStateKind::Idle, result.error().detail, backend_open_config.device_id);
        set_error(std::string{capture_error_name(result.error().kind)});
        return;
    }
    set_state(CaptureStateKind::Ready, {}, backend_open_config.device_id);
    set_error({});
}

void CapturePipelineService::Impl::apply_close() {
    stop_recording_internal("stop");
    if (backend != nullptr) {
        backend->stop();
    }
    drain_ring();
    fail_pending_still(CaptureError{CaptureErrorKind::Cancelled, "closed"});
    set_state(CaptureStateKind::Closed, {}, backend_open_config.device_id);
}

void CapturePipelineService::Impl::on_backend_event(CaptureEvent event) {
    switch (event.kind) {
    case CaptureEventKind::Interrupted:
        // Finalize any recording with the stop reason, then pause (media-capture section 9).
        stop_recording_internal("interrupted");
        set_state(CaptureStateKind::Interrupted, {}, backend_open_config.device_id);
        break;
    case CaptureEventKind::DeviceLost:
        stop_recording_internal("device_lost");
        fail_pending_still(CaptureError{CaptureErrorKind::DeviceLost, "device lost"});
        drain_ring();
        set_state(CaptureStateKind::DeviceLost, "device_lost", backend_open_config.device_id);
        break;
    case CaptureEventKind::DevicesChanged:
        refresh_devices_impl();
        break;
    case CaptureEventKind::Resumed:
        // The interruption ended; the app decides whether to reopen (no implicit resume).
        break;
    case CaptureEventKind::Backgrounded:
        apply_close();
        break;
    }
}

void CapturePipelineService::Impl::stop_recording_internal(std::string_view reason) {
    bool was_recording = false;
    {
        std::lock_guard lock(pending_mutex);
        was_recording = recording;
        recording = false;
        pending_recording_reason = std::string(reason);
    }
    if (!was_recording) {
        return;
    }
    if (backend != nullptr) {
        backend->stop_recording();
    }
}

bool CapturePipelineService::Impl::on_frame(FrameMeta meta, std::span<const std::uint8_t> pixels) {
    // Copy into a pool lease and push DropOldest. The producer never blocks (design 4.3).
    // The budget charge comes first (heavy-memory-v1 section 4.3): a refusal is a counted drop
    // with `budget_exceeded` in `error()`, never a stall and never a silent growth. The charge
    // is refunded on every path that does not end with the lease queued.
    if (!try_charge_lease(pixels.size())) {
        set_error(std::string{capture_error_name(CaptureErrorKind::BudgetExceeded)});
        ++dropped_count;
        return false;
    }
    auto acquired = pool->acquire(pixels.size(), meta);
    if (!acquired.has_value()) {
        {
            std::lock_guard lock(ring_mutex);
            if (ring_count > 0) {
                // Free the oldest queued lease to make room, counted as dropped.
                return_lease(ring[ring_head]);
                ++dropped_count;
                for (std::size_t index = 0; index + 1 < ring_count; ++index) {
                    const std::size_t from =
                        detail::capture_ring_index(ring_head + index + 1, ring_capacity);
                    const std::size_t to =
                        detail::capture_ring_index(ring_head + index, ring_capacity);
                    ring[to] = std::move(ring[from]);
                }
                --ring_count;
            }
        }
        acquired = pool->acquire(pixels.size(), meta);
        if (!acquired.has_value()) {
            release_lease_budget(pixels.size());
            ++dropped_count;
            return false;
        }
    }
    FrameLease lease = std::move(*acquired);
    const std::size_t copy = std::min(pixels.size(), lease.pixels().size());
    if (copy > 0) {
        std::memcpy(lease.pixels().data(), pixels.data(), copy);
    }
    // Mirror rule (media-capture section 4): front previews mirrored. The stage honours the
    // flag, so the pipeline only decides it - capture (still) never sets it.
    if (backend_open_config.mirror) {
        FrameMeta with_mirror = lease.meta();
        with_mirror.flags |= kFrameMirrored;
        lease.set_meta(with_mirror);
    }
    {
        std::lock_guard lock(ring_mutex);
        if (ring_count >= ring_capacity) {
            // DropOldest: evict the head, count it, never block the producer.
            return_lease(ring[ring_head]);
            ++dropped_count;
            ring_head = detail::capture_ring_index(ring_head + 1, ring_capacity);
            --ring_count;
        }
        const std::size_t tail = detail::capture_ring_index(ring_head + ring_count, ring_capacity);
        ring[tail] = std::move(lease);
        ++ring_count;
        ++pushed_count;
    }
    ++frames_in_count;
    notify_work();
    return true;
}

void CapturePipelineService::Impl::publish_metrics_if_due() {
    const double now = clock->now_seconds();
    if (last_publish_seconds >= 0.0 &&
        now - last_publish_seconds < config.metrics_min_interval_seconds) {
        return;
    }
    last_publish_seconds = now;
    CaptureMetrics snapshot;
    snapshot.frames_in = frames_in_count.load(std::memory_order_acquire);
    snapshot.frames_out = frames_out_count.load(std::memory_order_acquire);
    snapshot.dropped = dropped_count.load(std::memory_order_acquire);
    const double elapsed = std::max(now - metrics_window_start, 1e-9);
    snapshot.fps = static_cast<double>(snapshot.frames_out - last_published_out) / elapsed;
    snapshot.latency_ms = last_latency_ms.load(std::memory_order_acquire);
    snapshot.stage = stage != nullptr ? stage->kind() : StageKind::Cpu;
    last_published_out = snapshot.frames_out;
    metrics_window_start = now;
    const double level = backend != nullptr ? std::clamp(backend->mic_level(), 0.0, 1.0) : 0.0;
    completions->post(runtime::CompletionPriority::Visible, [this, snapshot, level]() {
        // S1 replacement point: ObservablePublisher<T> does this with a mailbox + one pending
        // flag. Interim: post once per due publish, coalesced by the interval.
        metrics_obs->set(snapshot);
        level_obs->set(level);
    });
}

void CapturePipelineService::Impl::refresh_devices_impl() {
    if (backend == nullptr) {
        return;
    }
    auto listed = backend->list_devices(enumerate_with_labels());
    if (!listed.has_value()) {
        set_error(std::string{capture_error_name(listed.error().kind)});
        return;
    }
    std::vector<DeviceInfo> snapshot = std::move(*listed);
    completions->post(runtime::CompletionPriority::Visible,
                      [this, snapshot = std::move(snapshot)]() mutable {
                          devices_obs->set(std::move(snapshot));
                      });
}

} // namespace tessera::appfw
