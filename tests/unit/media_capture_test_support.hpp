// SPDX-License-Identifier: MIT
//
// Shared fixture of the MediaCaptureService suite (docs/specs/media-capture-v1.md; issue #455).
// Deterministic end to end: ManualClock, hand-drained CompletionQueue, FakePermissionBackend for
// the permission table and FakeCaptureDevice as the in-memory capture device. No wall clock, no
// sleep, no real device.

#pragma once

#include "tessera/appfw/capture_fake.hpp"
#include "tessera/appfw/media_capture_service.hpp"
#include "tessera/appfw/permission_fake.hpp"
#include "tessera/appfw/permission_service.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace media_capture_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
namespace ui = tessera::ui;

inline int failures = 0;

inline bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: media_capture: " << message << "\n";
        ++failures;
    }
    return condition;
}

inline void note_case(std::string_view name) {
    tessera::testing::err() << "case: " << name << "\n";
}

[[nodiscard]] inline std::vector<appfw::DeviceInfo> sample_devices() {
    return {
        {"cam-front", "Front Camera", appfw::Facing::Front, true, appfw::CaptureDeviceKind::Camera},
        {"cam-back", "Back Camera", appfw::Facing::Back, false, appfw::CaptureDeviceKind::Camera},
        {"mic-builtin", "Built-in Microphone", appfw::Facing::Unknown, true,
         appfw::CaptureDeviceKind::Microphone},
    };
}

[[nodiscard]] inline appfw::CaptureOpenConfig camera_config(std::string_view device_id = {}) {
    appfw::CaptureOpenConfig config;
    config.device_id = std::string(device_id);
    config.width = 8;
    config.height = 6;
    config.fps = 30;
    config.kind = appfw::CaptureDeviceKind::Camera;
    return config;
}

[[nodiscard]] inline appfw::CaptureOpenConfig microphone_config() {
    appfw::CaptureOpenConfig config;
    config.width = 0;
    config.height = 0;
    config.fps = 30;
    config.kind = appfw::CaptureDeviceKind::Microphone;
    return config;
}

[[nodiscard]] inline appfw::RecordingConfig video_recording() {
    appfw::RecordingConfig config;
    config.include_video = true;
    config.include_audio = false;
    config.container = std::string(appfw::kRecordingContainerMp4);
    return config;
}

[[nodiscard]] inline appfw::RecordingConfig audio_recording() {
    appfw::RecordingConfig config;
    config.include_video = false;
    config.include_audio = true;
    config.container = std::string(appfw::kRecordingContainerM4a);
    return config;
}

struct Fixture {
    explicit Fixture(appfw::PermissionState camera_state = appfw::PermissionState::Granted,
                     appfw::PermissionState microphone_state = appfw::PermissionState::Granted,
                     appfw::MediaCaptureConfig config = {})
        : device(clock, completions) {
        permission_backend.set_state(appfw::Permission::Camera, camera_state);
        permission_backend.set_state(appfw::Permission::Microphone, microphone_state);
        (void)permissions.refresh();
        device.set_devices(sample_devices());
        service = std::make_unique<appfw::MediaCaptureService>(permissions, completions, device,
                                                               std::move(config));
        service->set_event_handler(
            [this](const appfw::CaptureEvent& event) { events.push_back(event); });
    }

    // Drains every completion posted so far.
    void drain() {
        for (int round = 0; round < 16 && !completions.empty(); ++round) {
            (void)completions.run(16);
        }
        scheduler.flush();
    }

    void open_ready(std::string_view device_id = "cam-front") {
        const auto started = service->start_preview(camera_config(device_id));
        expect(started.has_value(), "start_preview is accepted under Granted");
        drain();
        expect(service->state().kind == appfw::CaptureStateKind::Ready,
               "start_preview reaches Ready after the completion drain");
    }

    void open_microphone_ready() {
        const auto started = service->start_preview(microphone_config());
        expect(started.has_value(), "microphone preview is accepted under Granted");
        drain();
        expect(service->state().kind == appfw::CaptureStateKind::Ready,
               "microphone session reaches Ready");
    }

    runtime::ManualClock clock;
    runtime::CompletionQueue completions;
    ui::UpdateScheduler scheduler;
    appfw::FakePermissionBackend permission_backend{completions, clock};
    appfw::PermissionService permissions{appfw::PermissionConfig{appfw::all_permissions_mask(), 16},
                                         permission_backend, completions, scheduler};
    appfw::FakeCaptureDevice device;
    std::unique_ptr<appfw::MediaCaptureService> service;
    std::vector<appfw::CaptureEvent> events;
};

} // namespace media_capture_test
