// SPDX-License-Identifier: MIT
//
// `MediaCaptureServiceImpl`: the shared state behind `MediaCaptureService` (public header
// media_capture_service.hpp). Private to src/appfw: a completion-posted callback holds a weak_ptr
// to it, so destroying the service detaches any late answer instead of delivering into freed
// state. The method bodies live in media_capture_service_state.cpp; the public facade lives in
// media_capture_service.cpp.

#pragma once

#include "tessera/appfw/media_capture_service.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw::detail {

[[nodiscard]] constexpr std::size_t kind_index(CaptureDeviceKind kind) noexcept {
    return kind == CaptureDeviceKind::Camera ? 0U : 1U;
}

[[nodiscard]] constexpr Permission permission_for(CaptureDeviceKind kind) noexcept {
    return kind == CaptureDeviceKind::Camera ? Permission::Camera : Permission::Microphone;
}

[[nodiscard]] constexpr CaptureStateKind blocked_state(PermissionState state) noexcept {
    switch (state) {
    case PermissionState::Granted:
        return CaptureStateKind::Ready;
    case PermissionState::NotDetermined:
    case PermissionState::Unknown:
        return CaptureStateKind::NeedsPermission;
    case PermissionState::Denied:
        return CaptureStateKind::Denied;
    case PermissionState::PermanentlyDenied:
        return CaptureStateKind::DeniedPermanently;
    case PermissionState::Restricted:
        return CaptureStateKind::Restricted;
    }
    return CaptureStateKind::NeedsPermission;
}

[[nodiscard]] constexpr bool permission_blocked_state(CaptureStateKind kind) noexcept {
    return kind == CaptureStateKind::NeedsPermission || kind == CaptureStateKind::Denied ||
           kind == CaptureStateKind::DeniedPermanently || kind == CaptureStateKind::Restricted;
}

[[nodiscard]] constexpr bool session_active_kind(CaptureStateKind kind) noexcept {
    return kind == CaptureStateKind::Opening || kind == CaptureStateKind::Ready ||
           kind == CaptureStateKind::Recording || kind == CaptureStateKind::Interrupted;
}

struct MediaCaptureServiceImpl : std::enable_shared_from_this<MediaCaptureServiceImpl> {
    MediaCaptureServiceImpl(PermissionService& permissions_in,
                            runtime::CompletionQueue& completions_in, CaptureBackend& backend_in,
                            MediaCaptureConfig config_in);

    PermissionService* permissions = nullptr;
    runtime::CompletionQueue* completions = nullptr;
    CaptureBackend* backend = nullptr;
    MediaCaptureConfig config;
    CaptureState state;
    std::string last_error;
    std::vector<DeviceInfo> devices;
    std::array<std::optional<std::string>, 2> selected;
    CaptureOpenConfig open_config;
    CaptureDeviceKind active_kind = CaptureDeviceKind::Camera;
    std::string active_device;
    bool still_in_flight = false;
    bool recording = false;
    bool recording_needs_camera = true;
    bool recording_needs_microphone = false;
    std::string recording_extension = std::string(kRecordingContainerMp4);
    std::uint64_t open_generation = 0;
    std::uint64_t recording_generation = 0;
    std::uint64_t file_sequence = 0;
    std::optional<MediaCaptureService::StillCallback> pending_still;
    std::optional<MediaCaptureService::RecordingCallback> pending_recording;
    std::string pending_recording_reason;
    MediaCaptureService::EventHandler event_handler;
    MediaCaptureService::FrameHandler frame_handler;
    std::vector<std::uint8_t> frame_scratch;
    bool event_dispatched = false;

    void set_state(CaptureStateKind kind, std::string error_text = {});
    void record_error(const CaptureError& error);
    [[nodiscard]] bool labels_allowed(CaptureDeviceKind kind) const;
    [[nodiscard]] std::optional<DeviceInfo> find_device(CaptureDeviceKind kind,
                                                        std::string_view id) const;
    [[nodiscard]] std::optional<DeviceInfo> choose_default(CaptureDeviceKind kind) const;
    std::expected<std::vector<DeviceInfo>, CaptureError> fetch_devices(CaptureDeviceKind kind);
    std::expected<void, CaptureError> require_permission(CaptureDeviceKind kind, bool apply_state);
    [[nodiscard]] std::string next_file_path(std::string_view prefix, std::string_view extension);
    void emit(CaptureEvent event);
    void fail_pending_still(CaptureError error);
    void request_recording_stop(std::string reason);
    void on_open_done(std::expected<void, CaptureError> result, std::uint64_t generation);
    void on_recording_done(std::expected<RecordingResult, CaptureError> result,
                           std::uint64_t generation);
    void handle_event(const CaptureEvent& event);
    [[nodiscard]] bool release_for_background();
};

} // namespace tessera::appfw::detail
