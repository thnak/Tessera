// SPDX-License-Identifier: MIT
//
// Shared harness of the capture contract suite (design compute-dataflow S2;
// docs/specs/media-capture-v1.md section 12). Header-only: the suite is split across
// capture_contract_tests.cpp (tests 1-13 of section 12) and capture_pipeline_tests.cpp
// (pool, command queue, thread and allocation proofs) because each TU has to stay inside the
// file-size budget, and the fixture is identical.
//
// Determinism: a ManualClock, a hand-drained CompletionQueue, a FakeCaptureDevice and a
// FakePermissionBackend. No wall clock, no sleep, no real device. The one threaded case uses
// a future with a hang-guard timeout only.
//
// Ownership: the fixture owns the clock, queue, scheduler, permission backend/service and the
// pool; the pipeline owns the fake it was built with, so a case scripts and reads it through
// `fake()` - a borrowed pointer kept from before the move. Declaration order matters: borrowed
// objects come first (the pipeline is destroyed before them, in reverse declaration order).

#pragma once

#include "tessera/appfw/capture_fake.hpp"
#include "tessera/appfw/capture_pipeline.hpp"
#include "tessera/appfw/capture_pool.hpp"
#include "tessera/appfw/capture_stage.hpp"
#include "tessera/appfw/permission_fake.hpp"
#include "tessera/appfw/permission_service.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace capture_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
namespace ui = tessera::ui;

inline int failures = 0;

inline bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: capture: " << message << "\n";
        ++failures;
    }
    return condition;
}

inline void note_case(std::string_view name) {
    tessera::testing::err() << "case: " << name << "\n";
}

[[nodiscard]] inline std::vector<appfw::DeviceInfo> two_cameras() {
    return {{"cam-front", "Front Camera", appfw::Facing::Front, true},
            {"cam-back", "Back Camera", appfw::Facing::Back, false}};
}

[[nodiscard]] inline appfw::CapturePipelineConfig small_config() {
    appfw::CapturePipelineConfig config;
    config.pool_capacity = 8;
    config.pool_max_frame_bytes = 4096;
    config.ring_capacity = 4;
    config.command_queue_depth = 4;
    config.metrics_min_interval_seconds = 0.25;
    return config;
}

struct Fixture {
    explicit Fixture(appfw::PermissionState camera_state = appfw::PermissionState::Granted,
                     std::vector<appfw::DeviceInfo> devices = two_cameras(),
                     appfw::CapturePipelineConfig config = small_config())
        : permission_backend(completions, clock),
          pool_(config.pool_capacity, config.pool_max_frame_bytes) {
        // PermissionService caches backend states at construction, so set the state BEFORE
        // constructing it (it is a member initialised above - rebuild it here is impossible,
        // so refresh from the backend the fixture just configured).
        permission_backend.set_state(appfw::Permission::Camera, camera_state);
        (void)permissions.refresh();
        auto device = std::make_unique<appfw::FakeCaptureDevice>(clock, completions);
        device->set_devices(devices);
        fake_ = device.get();
        pipeline = std::make_unique<appfw::CapturePipelineService>(
            std::move(device), std::make_unique<appfw::CpuStage>(), pool_, scheduler, completions,
            clock, &permissions, config);
    }

    [[nodiscard]] appfw::FakeCaptureDevice& fake() noexcept {
        return *fake_;
    }
    [[nodiscard]] appfw::FramePool& pool() noexcept {
        return pool_;
    }
    [[nodiscard]] appfw::CapturePipelineService& svc() noexcept {
        return *pipeline;
    }

    void drain() {
        for (int round = 0; round < 16 && !completions.empty(); ++round) {
            completions.run(16);
        }
        scheduler.flush();
    }

    std::size_t step(int count = 1) {
        std::size_t processed = 0;
        for (int index = 0; index < count; ++index) {
            processed += pipeline->step_once();
            drain();
        }
        return processed;
    }

    void open_ready(std::string_view device_id = "cam-front", int width = 4, int height = 3,
                    int fps = 30) {
        pipeline->open(device_id, width, height, fps);
        step(1);
        expect(pipeline->current_state() == appfw::CaptureStateKind::Ready,
               "open reaches Ready under Granted");
    }

    void close_and_drain() {
        pipeline->close();
        step(1);
        drain();
    }

    runtime::ManualClock clock;
    runtime::CompletionQueue completions;
    ui::UpdateScheduler scheduler;
    appfw::FakePermissionBackend permission_backend;
    appfw::PermissionService permissions{appfw::PermissionConfig{appfw::all_permissions_mask(), 16},
                                         permission_backend, completions, scheduler};
    appfw::FramePool pool_;
    appfw::FakeCaptureDevice* fake_ = nullptr;
    std::unique_ptr<appfw::CapturePipelineService> pipeline;
};

} // namespace capture_test
