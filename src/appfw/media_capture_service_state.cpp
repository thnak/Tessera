// SPDX-License-Identifier: MIT
//
// The state-machine half of MediaCaptureService (docs/specs/media-capture-v1.md): device snapshots
// and selection, the permission gate, open/recording completion handlers and normalized events.
// The public facade and input validation live in media_capture_service.cpp.

#include "media_capture_service_impl.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw::detail {

MediaCaptureServiceImpl::MediaCaptureServiceImpl(PermissionService& permissions_in,
                                                 runtime::CompletionQueue& completions_in,
                                                 CaptureBackend& backend_in,
                                                 MediaCaptureConfig config_in)
    : permissions(&permissions_in),
      completions(&completions_in),
      backend(&backend_in),
      config(std::move(config_in)) {}

void MediaCaptureServiceImpl::set_state(CaptureStateKind kind, std::string error_text) {
    state.kind = kind;
    state.error = std::move(error_text);
    state.device = active_device;
}

void MediaCaptureServiceImpl::record_error(const CaptureError& error) {
    last_error = std::string{capture_error_name(error.kind)};
}

bool MediaCaptureServiceImpl::labels_allowed(CaptureDeviceKind kind) const {
    return permissions->status(permission_for(kind)) == PermissionState::Granted;
}

std::optional<DeviceInfo> MediaCaptureServiceImpl::find_device(CaptureDeviceKind kind,
                                                               std::string_view id) const {
    for (const DeviceInfo& info : devices) {
        if (info.kind == kind && info.id == id) {
            return info;
        }
    }
    return std::nullopt;
}

std::optional<DeviceInfo> MediaCaptureServiceImpl::choose_default(CaptureDeviceKind kind) const {
    for (const DeviceInfo& info : devices) {
        if (info.kind == kind && info.is_default) {
            return info;
        }
    }
    for (const DeviceInfo& info : devices) {
        if (info.kind == kind) {
            return info;
        }
    }
    return std::nullopt;
}

std::expected<std::vector<DeviceInfo>, CaptureError>
MediaCaptureServiceImpl::fetch_devices(CaptureDeviceKind kind) {
    auto listed = backend->list_devices(kind, labels_allowed(kind));
    if (!listed.has_value()) {
        record_error(listed.error());
        return std::unexpected(listed.error());
    }
    if (listed->size() > config.max_devices) {
        listed->resize(config.max_devices);
    }
    devices = *listed;
    auto& slot = selected[kind_index(kind)];
    if (!slot.has_value() || !find_device(kind, *slot).has_value()) {
        const auto fallback = choose_default(kind);
        slot = fallback.has_value() ? std::optional<std::string>(fallback->id) : std::nullopt;
    }
    return *listed;
}

std::expected<void, CaptureError>
MediaCaptureServiceImpl::require_permission(CaptureDeviceKind kind, bool apply_state) {
    const Permission permission = permission_for(kind);
    const PermissionState permission_state = permissions->status(permission);
    if (permission_state == PermissionState::Granted) {
        return {};
    }
    if (apply_state) {
        active_device = selected[kind_index(kind)].value_or(active_device);
        set_state(blocked_state(permission_state), "permission_denied");
    }
    last_error = std::string{capture_error_name(CaptureErrorKind::PermissionDenied)};
    return std::unexpected(
        CaptureError{CaptureErrorKind::PermissionDenied, std::string{permission_name(permission)}});
}

std::string MediaCaptureServiceImpl::next_file_path(std::string_view prefix,
                                                    std::string_view extension) {
    ++file_sequence;
    std::string path = config.storage_scope;
    path += '/';
    path += config.captures_directory;
    path += '/';
    path += prefix;
    path += '-';
    path += std::to_string(file_sequence);
    path += '.';
    path += extension;
    return path;
}

void MediaCaptureServiceImpl::emit(CaptureEvent event) {
    if (event.kind != CaptureEventKind::DevicesChanged && event.device_id.empty()) {
        event.device_id = active_device;
    }
    if (event_handler) {
        event_handler(event);
    }
}

void MediaCaptureServiceImpl::fail_pending_still(CaptureError error) {
    auto done = std::move(pending_still);
    pending_still.reset();
    still_in_flight = false;
    if (done.has_value() && *done) {
        auto callback = std::move(*done);
        (void)completions->post(
            runtime::CompletionPriority::Visible,
            [callback = std::move(callback), error = std::move(error)]() mutable {
                callback(std::unexpected(std::move(error)));
            });
    }
}

void MediaCaptureServiceImpl::request_recording_stop(std::string reason) {
    if (!recording) {
        return;
    }
    pending_recording_reason = std::move(reason);
    backend->stop_recording();
}

void MediaCaptureServiceImpl::on_open_done(std::expected<void, CaptureError> result,
                                           std::uint64_t generation) {
    if (generation != open_generation || state.kind != CaptureStateKind::Opening) {
        return;
    }
    if (result.has_value()) {
        last_error.clear();
        set_state(CaptureStateKind::Ready);
        return;
    }
    record_error(result.error());
    if (result.error().kind == CaptureErrorKind::PermissionDenied) {
        set_state(blocked_state(permissions->status(permission_for(active_kind))),
                  "permission_denied");
    } else {
        set_state(CaptureStateKind::Idle, last_error);
    }
}

void MediaCaptureServiceImpl::on_recording_done(std::expected<RecordingResult, CaptureError> result,
                                                std::uint64_t generation) {
    if (generation != recording_generation || !recording || !pending_recording.has_value()) {
        return;
    }
    auto done = std::move(*pending_recording);
    pending_recording.reset();
    recording = false;
    std::string reason_override = std::move(pending_recording_reason);
    pending_recording_reason.clear();
    if (!result.has_value()) {
        record_error(result.error());
        if (state.kind == CaptureStateKind::Recording) {
            set_state(CaptureStateKind::Ready, last_error);
        }
        if (done) {
            done(std::unexpected(std::move(result.error())));
        }
        return;
    }
    RecordingResult value = *result;
    if (!reason_override.empty()) {
        value.stop_reason = reason_override;
    }
    if (value.stop_reason.empty()) {
        value.stop_reason = "stop";
    }
    if (value.path.empty()) {
        value.path = next_file_path("recording", recording_extension);
    }
    const std::string& reason = value.stop_reason;
    if (reason == "stop") {
        if (state.kind == CaptureStateKind::Recording) {
            last_error.clear();
            set_state(CaptureStateKind::Ready);
        }
    } else if (reason == "storage_full") {
        last_error = std::string{capture_error_name(CaptureErrorKind::StorageFull)};
        if (state.kind == CaptureStateKind::Recording) {
            set_state(CaptureStateKind::Ready, last_error);
        }
    } else if (reason == "interrupted") {
        if (!permission_blocked_state(state.kind)) {
            set_state(CaptureStateKind::Interrupted);
        }
    } else if (reason == "device_lost") {
        last_error = std::string{capture_error_name(CaptureErrorKind::DeviceLost)};
        set_state(CaptureStateKind::DeviceLost, last_error);
    } else if (reason == "backgrounded") {
        if (state.kind == CaptureStateKind::Recording) {
            set_state(CaptureStateKind::Closed);
        }
    } else {
        last_error = reason;
        if (state.kind == CaptureStateKind::Recording) {
            set_state(CaptureStateKind::Ready, reason);
        }
    }
    if (done) {
        done(std::move(value));
    }
}

bool MediaCaptureServiceImpl::release_for_background() {
    if (!session_active_kind(state.kind)) {
        return false;
    }
    request_recording_stop("backgrounded");
    fail_pending_still(CaptureError{CaptureErrorKind::Cancelled, "backgrounded"});
    ++open_generation;
    backend->stop();
    frame_scratch.clear();
    set_state(CaptureStateKind::Closed);
    return true;
}

void MediaCaptureServiceImpl::handle_event(const CaptureEvent& event) {
    event_dispatched = true;
    switch (event.kind) {
    case CaptureEventKind::Interrupted:
        request_recording_stop("interrupted");
        if (state.kind == CaptureStateKind::Opening || state.kind == CaptureStateKind::Ready ||
            state.kind == CaptureStateKind::Recording) {
            set_state(CaptureStateKind::Interrupted);
        }
        emit(event);
        break;
    case CaptureEventKind::Resumed:
        emit(event);
        break;
    case CaptureEventKind::DeviceLost:
        request_recording_stop("device_lost");
        fail_pending_still(CaptureError{CaptureErrorKind::DeviceLost, "device lost"});
        ++open_generation;
        backend->stop();
        frame_scratch.clear();
        last_error = std::string{capture_error_name(CaptureErrorKind::DeviceLost)};
        set_state(CaptureStateKind::DeviceLost, last_error);
        emit(event);
        break;
    case CaptureEventKind::DevicesChanged: {
        auto cameras = backend->list_devices(CaptureDeviceKind::Camera,
                                             labels_allowed(CaptureDeviceKind::Camera));
        auto microphones = backend->list_devices(CaptureDeviceKind::Microphone,
                                                 labels_allowed(CaptureDeviceKind::Microphone));
        if (!cameras.has_value()) {
            record_error(cameras.error());
        }
        if (!microphones.has_value()) {
            record_error(microphones.error());
        }
        devices.clear();
        auto append = [this](std::expected<std::vector<DeviceInfo>, CaptureError>& listed) {
            if (!listed.has_value()) {
                return;
            }
            for (const DeviceInfo& info : *listed) {
                if (devices.size() >= config.max_devices) {
                    break;
                }
                devices.push_back(info);
            }
        };
        append(cameras);
        append(microphones);
        for (const CaptureDeviceKind kind :
             {CaptureDeviceKind::Camera, CaptureDeviceKind::Microphone}) {
            auto& slot = selected[kind_index(kind)];
            if (slot.has_value() && find_device(kind, *slot).has_value()) {
                continue;
            }
            const auto fallback = choose_default(kind);
            slot = fallback.has_value() ? std::optional<std::string>(fallback->id) : std::nullopt;
        }
        emit(event);
        break;
    }
    case CaptureEventKind::Backgrounded:
        if (release_for_background()) {
            emit(event);
        }
        break;
    }
}

} // namespace tessera::appfw::detail
