// SPDX-License-Identifier: MIT
//
// The public facade of MediaCaptureService (docs/specs/media-capture-v1.md): input validation,
// immediate `expected` refusals, and the call into the backend seam. State transitions and the
// completion handlers live in media_capture_service_state.cpp; the shared state is declared in
// media_capture_service_impl.hpp.

#include "media_capture_service_impl.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw {

MediaCaptureService::MediaCaptureService(PermissionService& permissions,
                                         runtime::CompletionQueue& completions,
                                         CaptureBackend& backend, MediaCaptureConfig config)
    : impl_(std::make_shared<detail::MediaCaptureServiceImpl>(permissions, completions, backend,
                                                              std::move(config))) {}

MediaCaptureService::~MediaCaptureService() = default;

std::expected<std::vector<DeviceInfo>, CaptureError>
MediaCaptureService::list_devices(CaptureDeviceKind kind) {
    return impl_->fetch_devices(kind);
}

std::expected<void, CaptureError> MediaCaptureService::select_device(CaptureDeviceKind kind,
                                                                     std::string_view device_id) {
    if (device_id.empty()) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidArgument)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidArgument, "device id empty"});
    }
    auto listed = impl_->fetch_devices(kind);
    if (!listed.has_value()) {
        return std::unexpected(listed.error());
    }
    if (!impl_->find_device(kind, device_id).has_value()) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::DeviceNotFound)};
        return std::unexpected(CaptureError{CaptureErrorKind::DeviceNotFound, "device not listed"});
    }
    impl_->selected[detail::kind_index(kind)] = std::string(device_id);
    return {};
}

std::optional<std::string> MediaCaptureService::selected_device(CaptureDeviceKind kind) const {
    return impl_->selected[detail::kind_index(kind)];
}

const std::vector<DeviceInfo>& MediaCaptureService::devices() const noexcept {
    return impl_->devices;
}

std::expected<void, CaptureError>
MediaCaptureService::start_preview(const CaptureOpenConfig& config) {
    auto permission = impl_->require_permission(config.kind, true);
    if (!permission.has_value()) {
        return permission;
    }
    if (config.fps <= 0 ||
        (config.kind == CaptureDeviceKind::Camera && (config.width <= 0 || config.height <= 0))) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidArgument)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidArgument, "bad preview size"});
    }
    if (config.rotation % 90 != 0) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidArgument)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidArgument, "bad rotation"});
    }
    const CaptureStateKind current = impl_->state.kind;
    if (current == CaptureStateKind::Opening || current == CaptureStateKind::Ready ||
        current == CaptureStateKind::Recording) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::Busy)};
        return std::unexpected(CaptureError{CaptureErrorKind::Busy, "session active"});
    }
    auto listed = impl_->fetch_devices(config.kind);
    if (!listed.has_value()) {
        return std::unexpected(listed.error());
    }
    std::string device_id = config.device_id;
    if (device_id.empty()) {
        device_id = impl_->selected[detail::kind_index(config.kind)].value_or("");
    }
    if (device_id.empty()) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::DeviceNotFound)};
        return std::unexpected(
            CaptureError{CaptureErrorKind::DeviceNotFound, "no device selected"});
    }
    const auto info = impl_->find_device(config.kind, device_id);
    if (!info.has_value()) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::DeviceNotFound)};
        return std::unexpected(CaptureError{CaptureErrorKind::DeviceNotFound, "device not listed"});
    }
    const std::size_t frame_bytes = config.kind == CaptureDeviceKind::Microphone
                                        ? 0U
                                        : static_cast<std::size_t>(config.width) *
                                              static_cast<std::size_t>(config.height) *
                                              (config.format == kFormatGray8  ? 1U
                                               : config.format == kFormatRgb8 ? 3U
                                                                              : 4U);
    constexpr std::size_t kMaxPreviewFrameBytes = 64U * 1024U * 1024U;
    if (frame_bytes > kMaxPreviewFrameBytes) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidArgument)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidArgument, "frame too large"});
    }
    impl_->selected[detail::kind_index(config.kind)] = device_id;
    impl_->active_kind = config.kind;
    impl_->active_device = device_id;
    impl_->open_config = config;
    impl_->open_config.device_id = device_id;
    impl_->open_config.mirror =
        config.kind == CaptureDeviceKind::Camera && info->facing == Facing::Front;
    impl_->frame_scratch.assign(frame_bytes, std::uint8_t{0});
    impl_->still_in_flight = false;
    impl_->pending_still.reset();
    ++impl_->open_generation;
    const std::uint64_t generation = impl_->open_generation;
    impl_->last_error.clear();
    impl_->set_state(CaptureStateKind::Opening);
    std::weak_ptr<detail::MediaCaptureServiceImpl> weak = impl_;
    const bool started = impl_->backend->start(
        impl_->open_config,
        [weak](FrameMeta meta, std::span<const std::uint8_t> pixels) -> bool {
            auto self = weak.lock();
            if (!self) {
                return false;
            }
            if (self->frame_handler) {
                self->frame_handler(meta, pixels);
            }
            return true;
        },
        [weak](CaptureEvent event) {
            if (auto self = weak.lock()) {
                self->handle_event(event);
            }
        },
        [weak, generation](std::expected<void, CaptureError> result) {
            if (auto self = weak.lock()) {
                self->on_open_done(std::move(result), generation);
            }
        });
    if (!started) {
        ++impl_->open_generation;
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::UnsupportedFormat)};
        impl_->set_state(CaptureStateKind::Idle, impl_->last_error);
        return std::unexpected(CaptureError{CaptureErrorKind::UnsupportedFormat, "open refused"});
    }
    return {};
}

std::expected<void, CaptureError> MediaCaptureService::stop_preview() {
    if (!detail::session_active_kind(impl_->state.kind) &&
        impl_->state.kind != CaptureStateKind::DeviceLost) {
        return {};
    }
    impl_->request_recording_stop("stop");
    impl_->fail_pending_still(CaptureError{CaptureErrorKind::Cancelled, "closed"});
    ++impl_->open_generation;
    impl_->backend->stop();
    impl_->frame_scratch.clear();
    impl_->last_error.clear();
    impl_->set_state(CaptureStateKind::Closed);
    return {};
}

void MediaCaptureService::set_rotation(std::uint32_t degrees) {
    if (degrees % 90 != 0) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidArgument)};
        return;
    }
    impl_->open_config.rotation = degrees % 360;
    if (detail::session_active_kind(impl_->state.kind) && impl_->backend->streaming()) {
        impl_->backend->set_rotation(impl_->open_config.rotation);
    }
}

std::expected<void, CaptureError> MediaCaptureService::capture_still(StillCallback on_done) {
    const bool active_session = impl_->state.kind == CaptureStateKind::Ready ||
                                impl_->state.kind == CaptureStateKind::Recording;
    if (active_session && impl_->active_kind != CaptureDeviceKind::Camera) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidState)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidState, "no camera session"});
    }
    auto permission = impl_->require_permission(CaptureDeviceKind::Camera, !active_session);
    if (!permission.has_value()) {
        return permission;
    }
    if (!active_session) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidState)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidState, "capture not ready"});
    }
    if (impl_->still_in_flight) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::Busy)};
        return std::unexpected(CaptureError{CaptureErrorKind::Busy, "still in flight"});
    }
    if (!on_done) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidArgument)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidArgument, "no callback"});
    }
    impl_->still_in_flight = true;
    impl_->pending_still = std::move(on_done);
    const std::uint64_t generation = impl_->open_generation;
    std::weak_ptr<detail::MediaCaptureServiceImpl> weak = impl_;
    impl_->backend->capture_still(
        [weak, generation](std::expected<StillResult, CaptureError> result) {
            auto self = weak.lock();
            if (!self || self->open_generation != generation || !self->pending_still.has_value()) {
                return;
            }
            auto done = std::move(*self->pending_still);
            self->pending_still.reset();
            self->still_in_flight = false;
            if (result.has_value()) {
                StillResult value = std::move(*result);
                if (value.path.empty()) {
                    value.path = self->next_file_path("still", "jpg");
                }
                if (value.width <= 0) {
                    value.width = self->open_config.width;
                }
                if (value.height <= 0) {
                    value.height = self->open_config.height;
                }
                self->last_error.clear();
                if (done) {
                    done(std::move(value));
                }
            } else {
                self->record_error(result.error());
                if (done) {
                    done(std::unexpected(std::move(result.error())));
                }
            }
        });
    return {};
}

std::expected<void, CaptureError>
MediaCaptureService::start_recording(const RecordingConfig& config, RecordingCallback on_done) {
    if (!config.include_video && !config.include_audio) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidArgument)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidArgument, "no media"});
    }
    const bool active_session = impl_->state.kind == CaptureStateKind::Ready ||
                                impl_->state.kind == CaptureStateKind::Recording;
    if (config.include_video) {
        auto permission = impl_->require_permission(CaptureDeviceKind::Camera, !active_session);
        if (!permission.has_value()) {
            return permission;
        }
    }
    if (config.include_audio) {
        auto permission = impl_->require_permission(CaptureDeviceKind::Microphone, !active_session);
        if (!permission.has_value()) {
            return permission;
        }
    }
    if (impl_->state.kind == CaptureStateKind::Recording) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::Busy)};
        return std::unexpected(CaptureError{CaptureErrorKind::Busy, "already recording"});
    }
    if (impl_->state.kind != CaptureStateKind::Ready) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidState)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidState, "capture not ready"});
    }
    const CaptureDeviceKind expected_kind =
        config.include_video ? CaptureDeviceKind::Camera : CaptureDeviceKind::Microphone;
    if (impl_->active_kind != expected_kind) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidState)};
        return std::unexpected(
            CaptureError{CaptureErrorKind::InvalidState, "session kind mismatch"});
    }
    const std::string_view expected_container =
        config.include_video ? kRecordingContainerMp4 : kRecordingContainerM4a;
    if (config.container != expected_container || !impl_->backend->supports_recording(config)) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::UnsupportedFormat)};
        return std::unexpected(
            CaptureError{CaptureErrorKind::UnsupportedFormat, "recording unsupported"});
    }
    if (!on_done) {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidArgument)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidArgument, "no callback"});
    }
    ++impl_->recording_generation;
    const std::uint64_t generation = impl_->recording_generation;
    impl_->recording = true;
    impl_->recording_needs_camera = config.include_video;
    impl_->recording_needs_microphone = config.include_audio;
    impl_->recording_extension = config.container;
    impl_->pending_recording_reason.clear();
    impl_->pending_recording = std::move(on_done);
    impl_->last_error.clear();
    impl_->set_state(CaptureStateKind::Recording);
    std::weak_ptr<detail::MediaCaptureServiceImpl> weak = impl_;
    const bool started = impl_->backend->start_recording(
        config, [weak, generation](std::expected<RecordingResult, CaptureError> result) {
            if (auto self = weak.lock()) {
                self->on_recording_done(std::move(result), generation);
            }
        });
    if (!started) {
        ++impl_->recording_generation;
        impl_->recording = false;
        impl_->pending_recording.reset();
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::UnsupportedFormat)};
        impl_->set_state(CaptureStateKind::Ready, impl_->last_error);
        return std::unexpected(
            CaptureError{CaptureErrorKind::UnsupportedFormat, "recording refused"});
    }
    return {};
}

std::expected<void, CaptureError> MediaCaptureService::stop_recording() {
    if (!impl_->recording || impl_->state.kind != CaptureStateKind::Recording ||
        impl_->pending_recording_reason == "stop") {
        impl_->last_error = std::string{capture_error_name(CaptureErrorKind::InvalidState)};
        return std::unexpected(CaptureError{CaptureErrorKind::InvalidState, "not recording"});
    }
    impl_->pending_recording_reason = "stop";
    impl_->backend->stop_recording();
    return {};
}

double MediaCaptureService::mic_level() const noexcept {
    const double level = impl_->backend->mic_level();
    return level < 0.0 ? 0.0 : (level > 1.0 ? 1.0 : level);
}

std::size_t MediaCaptureService::pump() {
    std::size_t frames = 0;
    const bool previewing = impl_->state.kind == CaptureStateKind::Ready ||
                            impl_->state.kind == CaptureStateKind::Recording;
    if (previewing && impl_->backend->streaming() &&
        impl_->active_kind == CaptureDeviceKind::Camera && !impl_->frame_scratch.empty()) {
        if (impl_->backend->poll_frame(impl_->frame_scratch).has_value()) {
            frames = 1;
        }
    }
    (void)poll_events();
    return frames;
}

void MediaCaptureService::set_frame_handler(FrameHandler handler) {
    impl_->frame_handler = std::move(handler);
}

std::size_t MediaCaptureService::poll_events() {
    std::size_t processed = 0;
    while (true) {
        impl_->event_dispatched = false;
        auto event = impl_->backend->poll_event();
        if (!event.has_value()) {
            break;
        }
        if (!impl_->event_dispatched) {
            impl_->handle_event(*event);
        }
        ++processed;
    }
    return processed;
}

void MediaCaptureService::on_app_state(AppState app_state) {
    if (app_state == AppState::Hidden || app_state == AppState::Suspended) {
        if (impl_->release_for_background()) {
            impl_->emit(CaptureEvent{CaptureEventKind::Backgrounded, impl_->active_device});
        }
        return;
    }
    if (app_state == AppState::Active && impl_->state.kind == CaptureStateKind::Interrupted) {
        impl_->emit(CaptureEvent{CaptureEventKind::Resumed, impl_->active_device});
    }
}

bool MediaCaptureService::sync_permission() {
    if (!detail::session_active_kind(impl_->state.kind)) {
        return false;
    }
    PermissionState denied_state =
        impl_->permissions->status(detail::permission_for(impl_->active_kind));
    bool denied = denied_state != PermissionState::Granted;
    if (impl_->recording) {
        if (impl_->recording_needs_camera &&
            impl_->permissions->status(Permission::Camera) != PermissionState::Granted) {
            denied = true;
            denied_state = impl_->permissions->status(Permission::Camera);
        }
        if (impl_->recording_needs_microphone &&
            impl_->permissions->status(Permission::Microphone) != PermissionState::Granted) {
            denied = true;
            denied_state = impl_->permissions->status(Permission::Microphone);
        }
    }
    if (!denied) {
        return false;
    }
    impl_->request_recording_stop("interrupted");
    impl_->fail_pending_still(
        CaptureError{CaptureErrorKind::PermissionDenied, "permission revoked"});
    ++impl_->open_generation;
    impl_->backend->stop();
    impl_->frame_scratch.clear();
    impl_->last_error = std::string{capture_error_name(CaptureErrorKind::PermissionDenied)};
    impl_->set_state(detail::blocked_state(denied_state), impl_->last_error);
    return true;
}

void MediaCaptureService::set_event_handler(EventHandler handler) {
    impl_->event_handler = std::move(handler);
}

const CaptureState& MediaCaptureService::state() const noexcept {
    return impl_->state;
}

const std::string& MediaCaptureService::last_error() const noexcept {
    return impl_->last_error;
}

} // namespace tessera::appfw
