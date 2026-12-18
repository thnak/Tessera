// SPDX-License-Identifier: MIT
//
// `MediaCaptureService`: the app-facing capture policy (docs/specs/media-capture-v1.md; issue
// #455). The platform half is `CaptureBackend` (`capture_backend.hpp`, with `FakeCaptureDevice` as
// the in-memory fake); everything below holds on every platform:
//
//   * **Permissions** (spec sections 7 and 8). Every operation that opens hardware reads the
//     cached `PermissionService::status()` for the device kind (`camera` or `microphone`) and
//     returns a `CaptureError` value on refusal. The service never prompts and notices a
//     revoked permission through `sync_permission()` (call it after permission `refresh()`).
//   * **Enumeration and selection** (section 3). `list_devices(kind)` is a snapshot with labels
//     stripped unless that kind's permission is `Granted`; `select_device` validates one device
//     id and remembers it per kind, falling back to the default device when the app has not chosen.
//   * **Lifecycle** (sections 4 and 8). One session at a time: Idle -> Opening -> Ready ->
//     Recording (or Interrupted / DeviceLost / Closed / a permission-blocked state). Backgrounding
//     releases the device and returning never reopens it implicitly.
//   * **Recording** (section 7). Start validates permission, state, container and capability before
//     any encoder runs; the completion fires once at stop with the scoped storage path, duration,
//     bytes and stop reason.
//   * **Events** (section 9, os-events-v1.md section 2.6). Interruptions, resumption, device loss,
//     device-list changes and background release are normalized `CaptureEvent` values delivered
//     through one handler, never OS callbacks.
//
// Single-threaded on the UI thread, like the other appfw policy services: completions arrive
// through the injected `CompletionQueue`, which a test drains by hand while advancing
// `ManualClock`. The heavier compute-pipeline service (`capture_pipeline.hpp`) is the ADR-102
// reference shape; this is the spec-level capture surface with no compute stage or frame ring.

#pragma once

#include "tessera/appfw/capture_backend.hpp"
#include "tessera/appfw/capture_types.hpp"
#include "tessera/appfw/lifecycle.hpp"
#include "tessera/appfw/permission_service.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

namespace detail {
struct MediaCaptureServiceImpl;
} // namespace detail

struct MediaCaptureConfig {
    // Bound on one device enumeration snapshot (spec section 3); the oldest extras are dropped.
    std::size_t max_devices = 64;
    // The storage-module scope and directory a recording/still path is chosen under (spec section
    // 7: the caller never supplies a path). The fake writes no file; a real back end resolves the
    // same token through the storage module.
    std::string storage_scope = "app-data";
    std::string captures_directory = "captures";
};

class MediaCaptureService {
public:
    using EventHandler = std::function<void(const CaptureEvent&)>;
    using StillCallback = std::function<void(std::expected<StillResult, CaptureError>)>;
    using RecordingCallback = std::function<void(std::expected<RecordingResult, CaptureError>)>;
    using FrameHandler = std::function<void(const FrameMeta&, std::span<const std::uint8_t>)>;

    // Every argument is borrowed and must outlive the service. The service is single-threaded on
    // the UI thread; completions are posted through `completions`.
    MediaCaptureService(PermissionService& permissions, runtime::CompletionQueue& completions,
                        CaptureBackend& backend, MediaCaptureConfig config = {});
    ~MediaCaptureService();
    MediaCaptureService(const MediaCaptureService&) = delete;
    MediaCaptureService& operator=(const MediaCaptureService&) = delete;
    MediaCaptureService(MediaCaptureService&&) = delete;
    MediaCaptureService& operator=(MediaCaptureService&&) = delete;

    // --- devices (spec section 3) --------------------------------------------------------------

    // Refreshes and returns the snapshot for `kind`. Labels are empty unless that kind's permission
    // is Granted; an empty list is not an error. Never prompts.
    [[nodiscard]] std::expected<std::vector<DeviceInfo>, CaptureError>
    list_devices(CaptureDeviceKind kind);
    // Selects `device_id` for `kind` after validating it against the current enumeration. Unknown
    // or removed ids are `device_not_found`; selection itself does not prompt.
    [[nodiscard]] std::expected<void, CaptureError> select_device(CaptureDeviceKind kind,
                                                                  std::string_view device_id);
    [[nodiscard]] std::optional<std::string> selected_device(CaptureDeviceKind kind) const;
    [[nodiscard]] const std::vector<DeviceInfo>& devices() const noexcept;

    // --- session (sections 4 and 8) ------------------------------------------------------------

    // Opens the selected (or configured) device after the permission gate. Immediate refusals are
    // returned as values; the transition Opening -> Ready arrives through the completion queue.
    // `config.kind` selects the permission (camera or microphone); the front-camera preview is
    // mirrored and every other facing is unmirrored (section 4).
    [[nodiscard]] std::expected<void, CaptureError> start_preview(const CaptureOpenConfig& config);
    // Releases the device. Idempotent; any active recording finalizes with reason "stop". No
    // implicit reopen follows (section 8).
    [[nodiscard]] std::expected<void, CaptureError> stop_preview();
    // Re-applies display rotation (multiples of 90 degrees) without reopening the session.
    void set_rotation(std::uint32_t degrees);

    // --- still capture (section 5) -------------------------------------------------------------

    // One still may be in flight per session; a second is `busy`. Immediate refusals are values;
    // an accepted call resolves its callback through the completion queue.
    [[nodiscard]] std::expected<void, CaptureError> capture_still(StillCallback on_done);

    // --- recording (section 7) -----------------------------------------------------------------

    // Validates permission, state, container and capability before starting; immediate refusals
    // are values and invoke no callback. The accepted recording resolves `on_done` exactly once at
    // stop with the scoped path, duration, bytes and stop reason.
    [[nodiscard]] std::expected<void, CaptureError> start_recording(const RecordingConfig& config,
                                                                    RecordingCallback on_done);
    [[nodiscard]] std::expected<void, CaptureError> stop_recording();

    // --- metering and driving ------------------------------------------------------------------

    // Normalized level in [0, 1] (section 6); a silent device reads 0.
    [[nodiscard]] double mic_level() const noexcept;
    // Drives a poll-style back end (the fake): one frame if the session streams video, then every
    // queued event. Returns the number of frames produced. A real callback back end needs no call.
    std::size_t pump();
    void set_frame_handler(FrameHandler handler);
    // Drains queued back-end events (a scripted hot-plug, interruption, resumption or loss).
    std::size_t poll_events();

    // --- lifecycle and permissions -------------------------------------------------------------

    // Hidden/Suspended releases an active session and emits `Backgrounded`; Active emits `Resumed`
    // after an interruption but never reopens (the app decides, section 8).
    void on_app_state(AppState state);
    // Re-checks the permission the active session needs (call after PermissionService::refresh()).
    // Returns true when an active session was released for a non-Granted state.
    bool sync_permission();
    void set_event_handler(EventHandler handler);

    // --- observation ---------------------------------------------------------------------------

    [[nodiscard]] const CaptureState& state() const noexcept;
    [[nodiscard]] const std::string& last_error() const noexcept;

private:
    std::shared_ptr<detail::MediaCaptureServiceImpl> impl_;
};

} // namespace tessera::appfw
