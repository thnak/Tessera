// SPDX-License-Identifier: MIT
//
// MediaCaptureService contract cases (docs/specs/media-capture-v1.md; issue #455): permission
// refusal as a value, device enumeration/selection, preview lifecycle, still capture and
// recording output. Deterministic under ManualClock + FakeCaptureDevice + FakePermissionBackend.

#include "media_capture_test_support.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace media_capture_test {

namespace {

void permission_denied_returns_values() {
    note_case("permission: Denied returns permission_denied values and starts no hardware");
    {
        Fixture fixture{appfw::PermissionState::Denied, appfw::PermissionState::Denied};
        const auto preview = fixture.service->start_preview(camera_config());
        expect(!preview.has_value() &&
                   preview.error().kind == appfw::CaptureErrorKind::PermissionDenied,
               "a denied camera start returns permission_denied");
        expect(preview.error().detail == "camera", "the denial names the camera permission");
        expect(fixture.service->state().kind == appfw::CaptureStateKind::Denied,
               "the state becomes Denied");
        expect(fixture.service->last_error() == "permission_denied",
               "last_error is the stable code");
        expect(fixture.device.start_count() == 0, "the back end was never started");

        bool still_called = false;
        const auto still = fixture.service->capture_still(
            [&still_called](std::expected<appfw::StillResult, appfw::CaptureError>) {
                still_called = true;
            });
        expect(!still.has_value() &&
                   still.error().kind == appfw::CaptureErrorKind::PermissionDenied,
               "a still under Denied is permission_denied");
        expect(fixture.device.count_kind(appfw::FakeCaptureCallKind::CaptureStill) == 0,
               "the back end saw no still call");
        expect(!still_called, "an immediate refusal invokes no callback");

        bool recording_called = false;
        const auto recording = fixture.service->start_recording(
            video_recording(),
            [&recording_called](std::expected<appfw::RecordingResult, appfw::CaptureError>) {
                recording_called = true;
            });
        expect(!recording.has_value() &&
                   recording.error().kind == appfw::CaptureErrorKind::PermissionDenied,
               "recording under Denied is permission_denied");
        expect(fixture.device.count_kind(appfw::FakeCaptureCallKind::StartRecording) == 0,
               "the back end saw no recording call");
        expect(!recording_called, "recording refusal invokes no callback");

        const auto microphone = fixture.service->start_preview(microphone_config());
        expect(!microphone.has_value() &&
                   microphone.error().kind == appfw::CaptureErrorKind::PermissionDenied &&
                   microphone.error().detail == "microphone",
               "a denied microphone start names the microphone permission");
    }
    {
        Fixture fixture{appfw::PermissionState::NotDetermined,
                        appfw::PermissionState::NotDetermined};
        const auto result = fixture.service->start_preview(camera_config());
        expect(!result.has_value() &&
                   fixture.service->state().kind == appfw::CaptureStateKind::NeedsPermission,
               "NotDetermined lands in needs_permission without prompting");
        expect(fixture.permission_backend.requests_for(appfw::Permission::Camera) == 0,
               "capture never prompts");
    }
    {
        Fixture fixture{appfw::PermissionState::PermanentlyDenied,
                        appfw::PermissionState::Restricted};
        const auto camera = fixture.service->start_preview(camera_config());
        expect(!camera.has_value() &&
                   fixture.service->state().kind == appfw::CaptureStateKind::DeniedPermanently,
               "PermanentlyDenied lands in denied_permanently");
        const auto microphone = fixture.service->start_preview(microphone_config());
        expect(!microphone.has_value() &&
                   fixture.service->state().kind == appfw::CaptureStateKind::Restricted,
               "Restricted lands in restricted");
        expect(fixture.device.start_count() == 0, "no hardware in any blocked state");
    }
}

void device_enumeration_and_selection() {
    note_case("devices: kind filtering, permission-stripped labels, selection and snapshot");
    {
        Fixture fixture{appfw::PermissionState::Denied, appfw::PermissionState::Denied};
        auto cameras = fixture.service->list_devices(appfw::CaptureDeviceKind::Camera);
        expect(cameras.has_value() && cameras->size() == 2, "two camera devices enumerate");
        expect(cameras->size() == 2 && (*cameras)[0].label.empty(),
               "labels are empty under Denied");
        auto microphones = fixture.service->list_devices(appfw::CaptureDeviceKind::Microphone);
        expect(microphones.has_value() && microphones->size() == 1 &&
                   (*microphones)[0].kind == appfw::CaptureDeviceKind::Microphone,
               "microphones are a separate kind");
        expect(microphones && (*microphones)[0].label.empty(), "microphone labels also gated");
    }
    {
        Fixture fixture;
        auto cameras = fixture.service->list_devices(appfw::CaptureDeviceKind::Camera);
        expect(cameras.has_value() && cameras->size() == 2 && (*cameras)[0].label == "Front Camera",
               "labels appear once Camera is Granted");
        expect(fixture.service->selected_device(appfw::CaptureDeviceKind::Camera) == "cam-front",
               "the default device is selected when the app has not chosen");

        const auto unknown =
            fixture.service->select_device(appfw::CaptureDeviceKind::Camera, "cam-usb");
        expect(!unknown.has_value() &&
                   unknown.error().kind == appfw::CaptureErrorKind::DeviceNotFound,
               "selecting an unknown id is device_not_found");
        const auto empty = fixture.service->select_device(appfw::CaptureDeviceKind::Camera, "");
        expect(!empty.has_value() && empty.error().kind == appfw::CaptureErrorKind::InvalidArgument,
               "an empty id is invalid_argument");
        expect(fixture.service->select_device(appfw::CaptureDeviceKind::Camera, "cam-back")
                   .has_value(),
               "selecting a valid device succeeds");
        expect(fixture.service->selected_device(appfw::CaptureDeviceKind::Camera) == "cam-back",
               "selection is remembered per kind");

        const auto snapshot = fixture.service->list_devices(appfw::CaptureDeviceKind::Camera);
        expect(snapshot.has_value() && snapshot->size() == 2,
               "the returned list is a snapshot copy");
        fixture.device.add_device({"cam-usb", "USB Camera", appfw::Facing::External, false,
                                   appfw::CaptureDeviceKind::Camera});
        fixture.device.script_devices_changed();
        (void)fixture.service->poll_events();
        expect(snapshot && snapshot->size() == 2,
               "a later hot-plug never mutates the earlier snapshot");
        expect(fixture.service->devices().size() == 4,
               "devices_changed refreshes the combined camera+microphone snapshot");
        expect(fixture.events.size() == 1 &&
                   fixture.events[0].kind == appfw::CaptureEventKind::DevicesChanged,
               "one devices_changed event per hot-plug");
        expect(fixture.service->selected_device(appfw::CaptureDeviceKind::Camera) == "cam-back",
               "selection survives a hot-plug while the device is still present");
        fixture.device.remove_device("cam-back");
        fixture.device.script_devices_changed();
        (void)fixture.service->poll_events();
        expect(fixture.service->selected_device(appfw::CaptureDeviceKind::Camera) == "cam-front",
               "a removed selection falls back to the default device");
    }
    {
        Fixture fixture{appfw::PermissionState::Denied, appfw::PermissionState::Granted};
        const auto started = fixture.service->start_preview(camera_config());
        expect(!started.has_value() &&
                   fixture.service->state().kind == appfw::CaptureStateKind::Denied,
               "enumeration under Denied does not open the device");
        expect(fixture.device.start_count() == 0, "no backend start for a denied camera");
        const auto microphone = fixture.service->start_preview(microphone_config());
        expect(microphone.has_value(), "a granted microphone starts even with camera denied");
        fixture.drain();
        expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready &&
                   fixture.device.open_config().kind == appfw::CaptureDeviceKind::Microphone,
               "microphone session gates on the microphone permission and opens mic kind");
    }
}

void preview_lifecycle_and_rotation() {
    note_case("session: Opening -> Ready, Busy, rotation without reopen, Closed");
    Fixture fixture;
    const auto started = fixture.service->start_preview(camera_config());
    expect(started.has_value(), "a granted preview is accepted");
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Opening,
           "the state is Opening before the completion is drained");
    expect(fixture.service->start_preview(camera_config()).error().kind ==
               appfw::CaptureErrorKind::Busy,
           "a second open while Opening is busy");
    fixture.drain();
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready,
           "the posted open completion moves to Ready");
    expect(fixture.device.start_count() == 1, "one backend start");
    expect(fixture.device.open_config().mirror, "the front camera preview is mirrored");

    const auto busy = fixture.service->start_preview(camera_config());
    expect(!busy.has_value() && busy.error().kind == appfw::CaptureErrorKind::Busy,
           "a second open while Ready is busy");
    fixture.service->set_rotation(90);
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready &&
               fixture.device.start_count() == 1,
           "rotation re-applies without reopen");
    expect(fixture.device.open_config().rotation == 90, "the rotation reaches the backend");
    fixture.service->set_rotation(45);
    expect(fixture.service->last_error() == "invalid_argument" &&
               fixture.device.open_config().rotation == 90,
           "a non-multiple of 90 is refused without changing rotation");

    const auto closed = fixture.service->stop_preview();
    expect(closed.has_value() && fixture.service->state().kind == appfw::CaptureStateKind::Closed,
           "stop_preview releases and lands in Closed");
    expect(fixture.service->stop_preview().has_value(), "stop_preview is idempotent");
    expect(fixture.service->start_preview(camera_config("cam-back")).has_value(),
           "the app can explicitly reopen after close");
    fixture.drain();
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready &&
               fixture.device.start_count() == 2,
           "the explicit reopen is a second backend start");
    expect(!fixture.device.open_config().mirror, "a back camera is never mirrored");
}

void still_capture_path_busy_and_shape() {
    note_case("still: scoped path, rotation, busy on a second in-flight call");
    Fixture fixture;
    fixture.open_ready("cam-back");
    fixture.service->set_rotation(90);
    std::optional<std::expected<appfw::StillResult, appfw::CaptureError>> first;
    const auto accepted = fixture.service->capture_still(
        [&first](std::expected<appfw::StillResult, appfw::CaptureError> result) {
            first = std::move(result);
        });
    expect(accepted.has_value(), "a still in Ready is accepted");
    std::optional<std::expected<appfw::StillResult, appfw::CaptureError>> second;
    const auto busy = fixture.service->capture_still(
        [&second](std::expected<appfw::StillResult, appfw::CaptureError> result) {
            second = std::move(result);
        });
    expect(!busy.has_value() && busy.error().kind == appfw::CaptureErrorKind::Busy,
           "a second concurrent still returns busy");
    fixture.drain();
    expect(!second.has_value(), "the refused second call invokes no callback");
    expect(first.has_value() && first->has_value(), "the first still resolves");
    if (first && first->has_value()) {
        expect((*first)->width == 8 && (*first)->height == 6, "still reports dimensions");
        expect((*first)->rotation == 90, "still reports the session rotation");
        expect(!(*first)->bytes.empty(), "still carries encoded bytes");
        expect((*first)->path.starts_with("app-data/captures/still-") &&
                   (*first)->path.ends_with(".jpg"),
               "the service chooses a scoped JPEG path");
    }
}

void recording_start_stop_and_output() {
    note_case("recording: start/stop resolves scoped path, duration, bytes and stop reason");
    {
        Fixture fixture;
        fixture.open_ready("cam-back");
        std::optional<std::expected<appfw::RecordingResult, appfw::CaptureError>> result;
        const auto started = fixture.service->start_recording(
            video_recording(),
            [&result](std::expected<appfw::RecordingResult, appfw::CaptureError> value) {
                result = std::move(value);
            });
        expect(started.has_value(), "recording starts in Ready");
        expect(fixture.service->state().kind == appfw::CaptureStateKind::Recording,
               "the state is Recording");
        const auto second = fixture.service->start_recording(
            video_recording(), [](std::expected<appfw::RecordingResult, appfw::CaptureError>) {});
        expect(!second.has_value() && second.error().kind == appfw::CaptureErrorKind::Busy,
               "a second start while Recording is busy");
        fixture.clock.advance(1.5);
        expect(fixture.service->stop_recording().has_value(), "stop_recording is accepted");
        expect(!fixture.service->stop_recording().has_value(), "a second stop is invalid_state");
        fixture.drain();
        expect(result.has_value() && result->has_value(), "stop resolves the recording result");
        if (result && result->has_value()) {
            expect((*result)->duration_ms == 1500, "duration is measured on the injected clock");
            expect((*result)->bytes > 0, "bytes written are reported");
            expect((*result)->stop_reason == "stop", "explicit stop reason");
            expect((*result)->path.starts_with("app-data/captures/recording-") &&
                       (*result)->path.ends_with(".mp4"),
                   "the service chooses a scoped MP4 path");
        }
        expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready,
               "explicit stop returns to Ready");
    }
    {
        Fixture fixture;
        fixture.open_microphone_ready();
        std::optional<std::expected<appfw::RecordingResult, appfw::CaptureError>> result;
        const auto started = fixture.service->start_recording(
            audio_recording(),
            [&result](std::expected<appfw::RecordingResult, appfw::CaptureError> value) {
                result = std::move(value);
            });
        expect(started.has_value(), "audio-only recording starts on a microphone session");
        fixture.clock.advance(0.25);
        expect(fixture.service->stop_recording().has_value(), "audio stop accepted");
        fixture.drain();
        expect(result && result->has_value(), "audio recording resolves");
        if (result && result->has_value()) {
            expect((*result)->duration_ms == 250, "audio duration");
            expect((*result)->bytes > 0, "audio bytes reported even with zero video frames");
            expect((*result)->stop_reason == "stop", "audio stop reason");
            expect((*result)->path.ends_with(".m4a"), "audio-only uses the M4A extension");
        }
        expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready,
               "audio session returns to Ready");
    }
    {
        Fixture fixture;
        fixture.open_ready("cam-back");
        bool called = false;
        appfw::RecordingConfig wrong = video_recording();
        wrong.container = std::string(appfw::kRecordingContainerM4a);
        const auto started = fixture.service->start_recording(
            wrong, [&called](std::expected<appfw::RecordingResult, appfw::CaptureError>) {
                called = true;
            });
        expect(!started.has_value() &&
                   started.error().kind == appfw::CaptureErrorKind::UnsupportedFormat,
               "an unsupported container fails at start");
        expect(!called, "an unsupported-format start invokes no callback");
        expect(fixture.device.count_kind(appfw::FakeCaptureCallKind::StartRecording) == 0,
               "the backend was not asked to encode the unsupported pair");
        expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready,
               "the session stays Ready");
    }
    {
        Fixture fixture;
        fixture.open_ready("cam-back");
        fixture.device.set_recording_supported(false);
        const auto started = fixture.service->start_recording(
            video_recording(), [](std::expected<appfw::RecordingResult, appfw::CaptureError>) {});
        expect(!started.has_value() &&
                   started.error().kind == appfw::CaptureErrorKind::UnsupportedFormat,
               "a backend without recording capability refuses at start");
    }
}

void mic_level_and_metering() {
    note_case("microphone: level in [0,1], silent reads 0");
    Fixture fixture;
    fixture.open_microphone_ready();
    fixture.device.set_mic_level(0.0);
    expect(fixture.service->mic_level() == 0.0, "a silent microphone reads 0");
    fixture.device.set_mic_level(0.75);
    expect(fixture.service->mic_level() == 0.75, "a sounding microphone reads its level");
    fixture.device.set_mic_level(2.0);
    expect(fixture.service->mic_level() == 1.0, "the service clamps the level to [0,1]");
    fixture.drain();
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready,
           "microphone session stays Ready");
}

} // namespace

int run_service_tests() {
    permission_denied_returns_values();
    device_enumeration_and_selection();
    preview_lifecycle_and_rotation();
    still_capture_path_busy_and_shape();
    recording_start_stop_and_output();
    mic_level_and_metering();
    return failures;
}

} // namespace media_capture_test
