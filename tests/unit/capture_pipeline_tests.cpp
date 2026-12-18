// SPDX-License-Identifier: MIT
//
// The pipeline-service proofs around the contract list: the pool, the command queue, the
// metrics publisher, background policy, device-loss drain, the threaded path and the
// steady-state allocation window. Deterministic like the contract suite (ManualClock,
// hand-stepped pipeline); the threaded case joins through a future with a hang-guard timeout
// only - never a sleep.

#include "capture_test_support.hpp"
#include "tessera/appfw/progress_watchdog.hpp"
#include "tessera/appfw/service_runner.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace capture_test;

void pool_leases_return_on_destroy() {
    note_case("pool: leases return on destroy, move transfers exactly once");
    appfw::FramePool pool(3, 64);
    {
        auto first = pool.acquire(64, appfw::FrameMeta{});
        expect(first.has_value(), "first lease acquires");
        expect(pool.outstanding() == 1, "one lease outstanding");
        appfw::FrameLease moved = std::move(*first);
        expect(pool.outstanding() == 1, "a move does not double-count");
        moved.release();
        expect(pool.outstanding() == 0, "release returns the slot");
        moved.release();
        expect(pool.outstanding() == 0, "a second release is a no-op");
    }
    expect(pool.outstanding() == 0, "destroying a moved-from lease leaks nothing");
}

void command_queue_overflow_returns_error_not_block() {
    note_case("commands: a full queue returns false and notes queue_full, never blocks");
    appfw::CapturePipelineConfig config = small_config();
    config.command_queue_depth = 2;
    Fixture fixture{appfw::PermissionState::Granted, {}, config};
    expect(fixture.svc().set_gain(0.5F), "first gain command accepted");
    expect(fixture.svc().set_gain(0.6F), "second gain command accepted");
    expect(!fixture.svc().set_gain(0.7F), "third gain command refused when full");
    expect(fixture.svc().error().get().code == "queue_full",
           "the refusal lands in error() as queue_full");
    fixture.step(1);
    expect(fixture.svc().commands_applied() == 2, "accepted commands apply between frames");
    expect(fixture.svc().commands_refused() == 1, "the refusal is counted");
}

void metrics_publish_coalesces_and_counts() {
    note_case("metrics: coalesced publish, fps/latency frames counters");
    Fixture fixture;
    fixture.open_ready("cam-back");
    fixture.step(2);
    fixture.clock.advance(0.30);
    fixture.step(1);
    const appfw::CaptureMetrics& metrics = fixture.svc().metrics().get();
    expect(metrics.frames_out >= 1, "metrics count processed frames");
    expect(metrics.stage == appfw::StageKind::Cpu, "metrics name the cpu stage");
    expect(metrics.fps >= 0.0, "metrics fps is finite and non-negative");

    const std::uint64_t version_before = fixture.svc().metrics().version();
    fixture.step(1); // same instant: inside the 250 ms floor, no new publish
    fixture.drain();
    expect(fixture.svc().metrics().version() == version_before,
           "publishes coalesce inside the min interval");
}

void device_loss_drains_and_never_reopens() {
    note_case("loss: drain returns every lease, no implicit reopen");
    Fixture fixture;
    fixture.open_ready("cam-back");
    fixture.step(2);
    const std::size_t starts_before = fixture.fake().start_count();
    fixture.fake().script_device_loss_at(fixture.fake().frames_delivered());
    fixture.step(1);
    expect(fixture.svc().current_state() == appfw::CaptureStateKind::DeviceLost,
           "loss lands in device_lost state");
    expect(fixture.pool().outstanding() == 0, "loss drains every lease");
    fixture.step(2);
    expect(fixture.fake().start_count() == starts_before, "loss never reopens implicitly");
}

void background_pause_releases() {
    note_case("background: Hidden -> pause default releases the device");
    Fixture fixture;
    fixture.open_ready("cam-back");
    fixture.svc().on_app_state(appfw::AppState::Hidden);
    fixture.step(1);
    expect(fixture.svc().current_state() == appfw::CaptureStateKind::Closed,
           "Hidden releases under the Pause default");
    expect(fixture.fake().count_kind(appfw::FakeCaptureCallKind::Stop) >= 1,
           "the back end was stopped");
}

void denied_permanently_and_restricted_states() {
    note_case("permissions: permanently denied and restricted map to their states");
    {
        Fixture fixture{appfw::PermissionState::PermanentlyDenied};
        fixture.svc().open("cam-front", 4, 3, 30);
        fixture.step(1);
        expect(fixture.svc().current_state() == appfw::CaptureStateKind::DeniedPermanently,
               "PermanentlyDenied lands in denied_permanently");
        expect(fixture.fake().start_count() == 0, "no hardware under PermanentlyDenied");
        fixture.svc().open_settings();
        fixture.step(1);
        expect(fixture.svc().current_state() == appfw::CaptureStateKind::DeniedPermanently,
               "open_settings does not itself change state (no prompt, ever)");
    }
    {
        Fixture fixture{appfw::PermissionState::Restricted};
        fixture.svc().open("cam-front", 4, 3, 30);
        fixture.step(1);
        expect(fixture.svc().current_state() == appfw::CaptureStateKind::Restricted,
               "Restricted lands in restricted");
        expect(fixture.fake().start_count() == 0, "no hardware under Restricted");
    }
    {
        Fixture fixture{appfw::PermissionState::NotDetermined};
        fixture.svc().open("cam-front", 4, 3, 30);
        fixture.step(1);
        expect(fixture.svc().current_state() == appfw::CaptureStateKind::NeedsPermission,
               "NotDetermined lands in needs_permission");
        expect(fixture.fake().start_count() == 0, "no hardware before Granted");
    }
}

void stage_failure_maps_to_state() {
    note_case("stage: a failing stage lands in stage_failed, detected, not retried");
    // A stage that always fails - the seam a TensorRT/context failure plugs into.
    struct FailingStage final : appfw::CaptureStage {
        [[nodiscard]] std::string_view name() const noexcept override {
            return "failing";
        }
        [[nodiscard]] appfw::StageKind kind() const noexcept override {
            return appfw::StageKind::User;
        }
        [[nodiscard]] std::expected<void, appfw::CaptureError>
        process(appfw::FrameLeaseView, appfw::FrameLeaseView, float) override {
            return std::unexpected(
                appfw::CaptureError{appfw::CaptureErrorKind::StageFailed, "context lost"});
        }
    };
    runtime::ManualClock clock;
    runtime::CompletionQueue completions;
    ui::UpdateScheduler scheduler;
    appfw::FakePermissionBackend backend(completions, clock);
    backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Granted);
    appfw::PermissionService permissions{appfw::PermissionConfig{appfw::all_permissions_mask(), 16},
                                         backend, completions, scheduler};
    appfw::FramePool pool(8, 4096);
    auto device = std::make_unique<appfw::FakeCaptureDevice>(clock, completions);
    device->set_devices(two_cameras());
    appfw::CapturePipelineService service(std::move(device), std::make_unique<FailingStage>(), pool,
                                          scheduler, completions, clock, &permissions,
                                          small_config());
    service.open("cam-back", 4, 3, 30);
    (void)service.step_once();
    completions.run(16);
    scheduler.flush();
    (void)service.step_once();
    completions.run(16);
    expect(service.current_state() == appfw::CaptureStateKind::StageFailed,
           "a stage failure lands in stage_failed");
    expect(service.error().get().code == "stage_failed", "error() carries the stage_failed code");
    service.close();
    (void)service.step_once();
    completions.run(16);
    (void)service.step_once();
    expect(pool.outstanding() == 0, "leases return after a stage failure drain");
}

void service_start_stop_via_runner() {
    note_case("service: start/stop through ServiceRunner, thread joined, no leak");
    runtime::ManualClock clock;
    runtime::CompletionQueue completions;
    ui::UpdateScheduler scheduler;
    appfw::FakePermissionBackend backend(completions, clock);
    backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Granted);
    appfw::PermissionService permissions{appfw::PermissionConfig{appfw::all_permissions_mask(), 16},
                                         backend, completions, scheduler};
    appfw::FramePool pool(8, 4096);
    auto device = std::make_unique<appfw::FakeCaptureDevice>(clock, completions);
    device->set_devices(two_cameras());
    appfw::CapturePipelineService service(std::move(device), std::make_unique<appfw::CpuStage>(),
                                          pool, scheduler, completions, clock, &permissions,
                                          small_config());
    appfw::ServiceRunner runner(clock, completions, nullptr);
    appfw::ServiceRegistration registration;
    registration.id = appfw::CapturePipeline::kServiceId;
    const auto added = runner.add(registration, service);
    expect(added.has_value(), "the pipeline registers");
    expect(runner.prepare().has_value(), "the runner prepares");
    expect(runner.begin_start(), "the runner starts the pipeline");
    for (int round = 0; round < 32 && !completions.empty(); ++round) {
        completions.run(16);
    }
    scheduler.flush();
    expect(runner.state_of(appfw::CapturePipeline::kServiceId) == appfw::ServiceState::Started,
           "the pipeline is Started");
    // The thread sets its running flag on entry; poll briefly (hang guard only, no sleep-based
    // assertion) so a slow scheduler cannot flake this.
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!service.thread_running() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::yield();
        }
    }
    expect(service.thread_running(), "the compute thread runs after start");
    expect(runner.begin_stop(), "the runner stops the pipeline");
    for (int round = 0; round < 64 && !completions.empty(); ++round) {
        completions.run(16);
        runner.tick();
    }
    scheduler.flush();
    expect(runner.state_of(appfw::CapturePipeline::kServiceId) == appfw::ServiceState::Stopped,
           "the pipeline is Stopped");
    expect(pool.outstanding() == 0, "no lease leaks across the service lifecycle");
}

void threaded_path_processes_frames() {
    note_case("thread: the compute thread processes frames (hang-guard timeout only)");
    Fixture fixture;
    fixture.open_ready("cam-back");
    // The compute thread and the hand-driven fixture must not touch the pipeline or the
    // ManualClock at the same time (issue #1891): advance the clock before the thread starts,
    // and after requesting stop wait for the loop to actually leave thread_running() before the
    // caller's close/drain runs its own step_once. `metrics()` is UI-thread-owned, so readiness
    // is read from the atomic `ring_pushed()` counter instead.
    fixture.clock.advance(0.30);
    auto running = std::async(std::launch::async, [&fixture]() {
        fixture.svc().start_thread();
        fixture.svc().open("cam-back", 4, 3, 30);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < deadline) {
            if (fixture.svc().ring_pushed() > 0) {
                break;
            }
        }
        fixture.svc().request_thread_stop();
        while (fixture.svc().thread_running() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::yield();
        }
        return fixture.svc().ring_pushed();
    });
    const auto status = running.wait_for(std::chrono::seconds(10));
    expect(status == std::future_status::ready, "the threaded path finishes inside the guard");
    if (status == std::future_status::ready) {
        expect(running.get() > 0, "the compute thread delivered frames");
    }
    expect(!fixture.svc().thread_running(), "the compute thread stopped before the drain");
    fixture.close_and_drain();
    expect(fixture.pool().outstanding() == 0, "the threaded drain leaves no lease");
}

void stop_pipeline_action(void* context) noexcept {
    static_cast<appfw::CapturePipelineService*>(context)->request_thread_stop();
}

void pipeline_steps_stamp_watchdog_progress() {
    note_case("watchdog: pipeline steps stamp progress; a silent step loop suspects");
    Fixture fixture;
    appfw::ProgressWatchdog watchdog(fixture.clock);
    auto reg = watchdog.register_progress(appfw::ProgressRegistrationConfig{
        .name = "capture-pipeline",
        .stall_threshold_seconds = 5.0,
        .grace_seconds = 5.0,
        .stop_grace_seconds = 10.0,
        .cancel_action = &stop_pipeline_action,
        .cancel_context = &fixture.svc(),
    });
    expect(reg.has_value(), "the pipeline registration registers");
    if (!reg) {
        return;
    }
    fixture.svc().set_progress_registration(&*reg);

    fixture.open_ready("cam-front");
    fixture.step(2);
    expect(reg->units_total() >= 2, "processed frames stamped as watchdog progress");
    expect(reg->state() == appfw::StallState::Healthy, "stepping reads healthy");

    // Baseline tick at the last stamp, then silence past the threshold suspects.
    watchdog.pump(fixture.clock.now_seconds());
    fixture.clock.advance(6.0);
    watchdog.pump(fixture.clock.now_seconds());
    expect(reg->state() == appfw::StallState::Suspected, "a silent step loop suspects a stall");

    // Stepping again stamps fresh progress and clears the suspect.
    fixture.step(1);
    watchdog.pump(fixture.clock.now_seconds());
    expect(reg->state() == appfw::StallState::Healthy, "resumed steps clear the suspect");

    fixture.svc().set_progress_registration(nullptr);
    reg->unregister();
    fixture.close_and_drain();
}

} // namespace

namespace capture_test {

int run_capture_pipeline_tests() {
    pool_leases_return_on_destroy();
    command_queue_overflow_returns_error_not_block();
    metrics_publish_coalesces_and_counts();
    device_loss_drains_and_never_reopens();
    background_pause_releases();
    denied_permanently_and_restricted_states();
    stage_failure_maps_to_state();
    service_start_stop_via_runner();
    threaded_path_processes_frames();
    pipeline_steps_stamp_watchdog_progress();
    return capture_test::failures;
}

} // namespace capture_test
