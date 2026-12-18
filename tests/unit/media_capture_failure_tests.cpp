// SPDX-License-Identifier: MIT
//
// MediaCaptureService failure and lifecycle cases (docs/specs/media-capture-v1.md; issue #455):
// open failure, interruptions, device loss with pending calls, storage-full stop, background
// release, permission revocation and normalized events. Deterministic under ManualClock.

#include "media_capture_test_support.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace media_capture_test {

namespace {

void open_failure_is_a_state_and_error_code() {
    note_case("failure: an async open failure lands in Idle with the stable error code");
    Fixture fixture;
    fixture.device.fail_next_open(appfw::CaptureError{appfw::CaptureErrorKind::DeviceBusy, "busy"});
    const auto started = fixture.service->start_preview(camera_config());
    expect(started.has_value(), "the request is accepted and the failure arrives asynchronously");
    fixture.drain();
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Idle,
           "an open failure returns to Idle");
    expect(fixture.service->state().error == "device_busy" &&
               fixture.service->last_error() == "device_busy",
           "the failure is the device_busy code, not a throw");
    expect(fixture.device.start_count() == 1, "the backend was asked once");
}

void interruption_finalizes_recording_and_resumes() {
    note_case("events: interruption finalizes recording, resumes without implicit reopen");
    Fixture fixture;
    fixture.open_ready("cam-back");
    std::optional<std::expected<appfw::RecordingResult, appfw::CaptureError>> result;
    const auto started = fixture.service->start_recording(
        video_recording(),
        [&result](std::expected<appfw::RecordingResult, appfw::CaptureError> value) {
            result = std::move(value);
        });
    expect(started.has_value(), "recording starts");
    expect(fixture.service->pump() == 1, "a preview frame flows before the interruption");
    fixture.device.script_interruption_at(fixture.device.frames_delivered());
    expect(fixture.service->pump() == 0, "the interrupted poll produces no frame");
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Interrupted,
           "the session pauses in Interrupted");
    expect(fixture.events.size() == 1 &&
               fixture.events[0].kind == appfw::CaptureEventKind::Interrupted &&
               fixture.events[0].device_id == "cam-back",
           "one normalized interrupted event names the device");
    fixture.drain();
    expect(result && result->has_value(), "the interrupted recording still resolves");
    if (result && result->has_value()) {
        expect((*result)->stop_reason == "interrupted", "the stop reason is interrupted");
        expect((*result)->bytes > 0 && !(*result)->path.empty(),
               "the finalized file keeps its bytes and scoped path");
    }
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Interrupted,
           "an interrupted recording does not jump back to Ready");

    // The interruption ends: the app learns through the event, and no implicit reopen happens.
    const std::size_t starts_before = fixture.device.start_count();
    fixture.device.script_resumed();
    (void)fixture.service->poll_events();
    expect(fixture.events.size() == 2 && fixture.events[1].kind == appfw::CaptureEventKind::Resumed,
           "scripted resumption emits one resumed event");
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Interrupted &&
               fixture.device.start_count() == starts_before,
           "resumption does not reopen the session implicitly");
    fixture.service->on_app_state(appfw::AppState::Active);
    expect(fixture.events.size() == 3 && fixture.events[2].kind == appfw::CaptureEventKind::Resumed,
           "returning to Active while interrupted also emits resumed");
    expect(fixture.device.start_count() == starts_before, "still no implicit reopen");
    expect(fixture.service->start_preview(camera_config("cam-back")).has_value(),
           "the app decides to restart explicitly");
    fixture.drain();
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready &&
               fixture.device.start_count() == starts_before + 1,
           "the explicit restart opens the device once");
}

void device_loss_rejects_pending_calls() {
    note_case("events: device_lost rejects a pending still and closes the session");
    Fixture fixture;
    fixture.open_ready("cam-back");
    std::vector<std::expected<appfw::StillResult, appfw::CaptureError>> results;
    const auto accepted = fixture.service->capture_still(
        [&results](std::expected<appfw::StillResult, appfw::CaptureError> value) {
            results.push_back(std::move(value));
        });
    expect(accepted.has_value(), "a still is pending in Ready");
    fixture.device.script_device_loss_at(fixture.device.frames_delivered());
    (void)fixture.service->pump();
    expect(fixture.service->state().kind == appfw::CaptureStateKind::DeviceLost,
           "the session closes in DeviceLost");
    expect(fixture.service->state().error == "device_lost" &&
               fixture.service->last_error() == "device_lost",
           "the state and last_error carry device_lost");
    expect(fixture.events.size() == 1 &&
               fixture.events[0].kind == appfw::CaptureEventKind::DeviceLost,
           "one device_lost event is emitted");
    fixture.drain();
    expect(results.size() == 1, "the pending still resolves exactly once");
    if (results.size() == 1) {
        expect(!results[0].has_value() &&
                   results[0].error().kind == appfw::CaptureErrorKind::DeviceLost,
               "the pending still is rejected with device_lost");
    }
    expect(!fixture.device.streaming(), "the fake no longer streams after loss");
    expect(fixture.service->stop_preview().has_value(), "stop_preview after loss is accepted");
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Closed,
           "a lost session is explicitly closed");
}

void storage_full_is_a_normalized_stop_reason() {
    note_case("recording: a backend-initiated stop flags storage_full and returns to Ready");
    Fixture fixture;
    fixture.open_ready("cam-back");
    std::optional<std::expected<appfw::RecordingResult, appfw::CaptureError>> result;
    expect(fixture.service
               ->start_recording(
                   video_recording(),
                   [&result](std::expected<appfw::RecordingResult, appfw::CaptureError> value) {
                       result = std::move(value);
                   })
               .has_value(),
           "recording starts");
    fixture.clock.advance(0.5);
    fixture.device.script_recording_stop("storage_full");
    (void)fixture.service->poll_events();
    fixture.drain();
    expect(result && result->has_value(), "the storage-full recording resolves with its bytes");
    if (result && result->has_value()) {
        expect((*result)->stop_reason == "storage_full", "stop reason is storage_full");
        expect((*result)->duration_ms == 500, "duration measured on the injected clock");
        expect((*result)->bytes > 0 && !(*result)->path.empty(),
               "the bytes written so far and the scoped path are returned");
    }
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready &&
               fixture.service->last_error() == "storage_full",
           "storage_full stops recording and lands Ready with the error code");
}

void background_releases_without_implicit_reopen() {
    note_case("lifecycle: backgrounding releases and emits backgrounded; Active never reopens");
    Fixture fixture;
    fixture.open_ready("cam-back");
    std::optional<std::expected<appfw::RecordingResult, appfw::CaptureError>> result;
    expect(fixture.service
               ->start_recording(
                   video_recording(),
                   [&result](std::expected<appfw::RecordingResult, appfw::CaptureError> value) {
                       result = std::move(value);
                   })
               .has_value(),
           "recording starts before backgrounding");
    fixture.clock.advance(0.25);
    const std::size_t starts_before = fixture.device.start_count();
    fixture.service->on_app_state(appfw::AppState::Hidden);
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Closed,
           "Hidden releases the device and lands in Closed");
    expect(fixture.device.start_count() == starts_before, "backgrounding does not reopen");
    expect(fixture.events.size() == 1 &&
               fixture.events[0].kind == appfw::CaptureEventKind::Backgrounded,
           "one backgrounded event is emitted");
    fixture.drain();
    expect(result && result->has_value(), "the backgrounded recording resolves");
    if (result && result->has_value()) {
        expect((*result)->stop_reason == "backgrounded", "the recording flags backgrounded");
        expect((*result)->duration_ms == 250, "duration is preserved");
    }
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Closed,
           "the recording completion does not reopen the state");
    fixture.service->on_app_state(appfw::AppState::Active);
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Closed &&
               fixture.device.start_count() == starts_before,
           "returning to Active never reopens implicitly");
    expect(fixture.service->start_preview(camera_config("cam-back")).has_value(),
           "the app explicitly asks again");
    fixture.drain();
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready &&
               fixture.device.start_count() == starts_before + 1,
           "the explicit open is the only reopen");
}

void permission_revocation_syncs_and_releases() {
    note_case("permission: sync_permission releases an active session after revocation");
    Fixture fixture;
    fixture.open_ready("cam-back");
    expect(!fixture.service->sync_permission(), "sync with Granted changes nothing");
    fixture.permission_backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Denied);
    (void)fixture.permissions.refresh();
    expect(fixture.service->sync_permission(), "sync reports the session released");
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Denied &&
               fixture.service->last_error() == "permission_denied",
           "the revoked session moves to Denied with permission_denied");
    expect(fixture.device.count_kind(appfw::FakeCaptureCallKind::Stop) >= 1,
           "the backend was stopped");
    expect(!fixture.service->sync_permission(), "a second sync with no session is a no-op");
    const auto refused = fixture.service->start_preview(camera_config("cam-back"));
    expect(!refused.has_value() &&
               refused.error().kind == appfw::CaptureErrorKind::PermissionDenied,
           "a denied session cannot reopen");
    expect(fixture.device.start_count() == 1, "no extra hardware start after revocation");
}

void microphone_recording_requires_microphone_permission() {
    note_case("permission: audio recording needs microphone permission");
    Fixture fixture{appfw::PermissionState::Granted, appfw::PermissionState::Denied};
    fixture.open_ready("cam-back");
    const auto audio = fixture.service->start_recording(
        audio_recording(), [](std::expected<appfw::RecordingResult, appfw::CaptureError>) {});
    expect(!audio.has_value() && audio.error().kind == appfw::CaptureErrorKind::PermissionDenied,
           "audio recording on a camera session without microphone permission is denied");
    expect(fixture.service->state().kind == appfw::CaptureStateKind::Ready,
           "a denial on an active session leaves that session state intact");
    expect(fixture.device.count_kind(appfw::FakeCaptureCallKind::StartRecording) == 0,
           "the backend never started a recording");
    const auto video = fixture.service->start_recording(
        video_recording(), [](std::expected<appfw::RecordingResult, appfw::CaptureError>) {});
    expect(video.has_value(), "video-only recording still needs only the camera permission");
}

void frame_handler_receives_preview_frames() {
    note_case("preview: pump drives frames through the frame handler");
    Fixture fixture;
    fixture.open_ready("cam-back");
    std::size_t frames = 0;
    std::uint64_t last_sequence = 0;
    fixture.service->set_frame_handler(
        [&frames, &last_sequence](const appfw::FrameMeta& meta,
                                  std::span<const std::uint8_t> pixels) {
            ++frames;
            last_sequence = meta.sequence;
            expect(!pixels.empty(), "a preview frame carries pixels");
        });
    expect(fixture.service->pump() == 1, "one frame is produced per pump");
    expect(fixture.service->pump() == 1, "a second pump produces the next frame");
    expect(frames == 2 && last_sequence == 1, "the frame handler saw both ordered frames");
    expect(!fixture.device.open_config().mirror, "the back camera preview is not mirrored");
}

} // namespace

int run_failure_tests() {
    open_failure_is_a_state_and_error_code();
    interruption_finalizes_recording_and_resumes();
    device_loss_rejects_pending_calls();
    storage_full_is_a_normalized_stop_reason();
    background_releases_without_implicit_reopen();
    permission_revocation_syncs_and_releases();
    microphone_recording_requires_microphone_permission();
    frame_handler_receives_preview_frames();
    return failures;
}

} // namespace media_capture_test
