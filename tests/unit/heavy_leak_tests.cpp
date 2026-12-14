// SPDX-License-Identifier: MIT
//
// Service-scope leak assertion helper (docs/design/appfw-vs-gpui.md section 9 item 2): the
// `heavy_leak_support.hpp` snapshot/compare in action.
//
// What this asserts, and why each one matters:
//
// * The helper passes on a clean stop: a budgeted capture host driven through open -> steps ->
//   trim -> close returns every seam (pool leases, pressure sinks, watchdog registrations,
//   budget reservations) to its pre-start baseline. This is the "after TaskScope::close() and
//   the reverse stop, nothing survives" gate the budget tests previously proved seam-by-seam
//   with hand-written equality checks.
// * The helper fails on a deliberately leaked lease (a `FrameLease` held past the checkpoint)
//   and on a deliberately leaked registration (an RAII sink/watchdog registration outliving
//   the scope) - a leak helper that cannot fail proves nothing. The negative probes use the
//   helper's own failure counter so the suite stays green while proving the probe tripped.

#include "capture_test_support.hpp"
#include "heavy_leak_support.hpp"
#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/capture_pressure_host.hpp"
#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/pressure_registry.hpp"
#include "tessera/appfw/progress_watchdog.hpp"
#include "tessera/runtime/clock.hpp"

#include <cstdint>
#include <memory>
#include <utility>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;

namespace {

using appfw::HeavyBudget;
using appfw::HeavyBudgetField;
using capture_test::expect;
using capture_test::note_case;

HeavyBudget leak_budget() {
    HeavyBudget budget;
    budget.cpu_arena_bytes = 1'000'000;
    budget.max_leases = 64;
    return budget;
}

// The budgeted stack (tracker first, pipeline charging it, host adopting it), mirroring
// `capture_pressure_host_tests.cpp`'s HostFixture so this TU stays self-contained.
struct LeakFixture {
    explicit LeakFixture(HeavyBudget budget)
        : tracker(budget),
          permission_backend(completions, clock),
          pool_(8, 4096) {
        permission_backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Granted);
        (void)permissions.refresh();
        auto device = std::make_unique<appfw::FakeCaptureDevice>(clock, completions);
        device->set_devices(capture_test::two_cameras());
        const auto config = capture_test::small_config();
        pipeline = std::make_unique<appfw::CapturePipelineService>(
            std::move(device), std::make_unique<appfw::CpuStage>(), pool_, scheduler, completions,
            clock, &permissions, config, &tracker);
        host = std::make_unique<appfw::CapturePressureHost>(*pipeline, pool_, budget);
        expect(host->adopt_tracker(tracker), "host adopts the pipeline's tracker pre-step");
    }

    void drain() {
        for (int round = 0; round < 16 && !completions.empty(); ++round) {
            completions.run(16);
        }
        scheduler.flush();
    }

    void open_ready() {
        pipeline->open("cam-back", 4, 3, 30);
        (void)host->step_once();
        drain();
        expect(pipeline->current_state() == appfw::CaptureStateKind::Ready, "open reaches Ready");
    }

    void close_and_drain() {
        pipeline->close();
        (void)host->step_once();
        drain();
    }

    appfw::HeavyBudgetTracker tracker;
    capture_test::runtime::ManualClock clock;
    capture_test::runtime::CompletionQueue completions;
    capture_test::ui::UpdateScheduler scheduler;
    appfw::FakePermissionBackend permission_backend;
    appfw::PermissionService permissions{appfw::PermissionConfig{appfw::all_permissions_mask(), 16},
                                         permission_backend, completions, scheduler};
    appfw::FramePool pool_;
    std::unique_ptr<appfw::CapturePipelineService> pipeline;
    std::unique_ptr<appfw::CapturePressureHost> host;
};

void clean_stop_returns_every_seam_to_baseline() {
    note_case("leak: clean budgeted stop returns pool/sinks/watchdog/budget to baseline");
    LeakFixture fixture(leak_budget());
    appfw::PressureRegistry registry(4);
    appfw::ProgressWatchdog watchdog(fixture.clock);
    // Baseline before the service registers anything (the GPUI snapshot point).
    const auto baseline = heavy_leak_test::capture_snapshot("capture_host", &fixture.pool_,
                                                            &registry, &watchdog, &fixture.tracker);
    expect(baseline.pool_leases == 0 && baseline.pressure_sinks == 0 &&
               baseline.watchdog_registrations == 0,
           "baseline starts empty on every seam");

    fixture.open_ready();
    expect(fixture.host->attach(registry), "host attaches to the registry");
    auto progress = watchdog.register_progress(
        appfw::ProgressRegistrationConfig{.name = "leak_capture", .stall_threshold_seconds = 5.0});
    expect(progress.has_value(), "watchdog registration accepted");
    if (progress.has_value()) {
        fixture.pipeline->set_progress_registration(&*progress);
    }
    for (int index = 0; index < 4; ++index) {
        (void)fixture.host->step_once();
        fixture.drain();
    }
    (void)registry.relieve(appfw::PressureLevel::Advisory);

    // The stop half of the contract: detach/unregister by the owner's hand, then close.
    fixture.pipeline->set_progress_registration(nullptr);
    if (progress.has_value()) {
        progress->unregister();
    }
    fixture.host->detach();
    fixture.close_and_drain();

    const auto after = heavy_leak_test::capture_snapshot("capture_host", &fixture.pool_, &registry,
                                                         &watchdog, &fixture.tracker);
    expect(heavy_leak_test::expect_no_new_leaks(baseline, after, "capture_host"),
           "no lease, sink, watchdog registration or reservation survives a clean stop");
    expect(after.live_bytes(HeavyBudgetField::CpuArenaBytes) == 0, "arena drained");
    expect(after.live_bytes(HeavyBudgetField::Leases) == 0, "lease count drained");
}

void leaked_lease_trips_the_assertion() {
    note_case("leak: a held FrameLease past the checkpoint trips the assertion");
    appfw::FramePool pool(2, 256);
    const auto baseline =
        heavy_leak_test::capture_snapshot("probe_pool", &pool, nullptr, nullptr, nullptr);
    appfw::FrameMeta meta{};
    auto acquired = pool.acquire(64, meta);
    expect(acquired.has_value(), "probe lease acquired");
    if (!acquired.has_value()) {
        return;
    }
    appfw::FrameLease held = std::move(*acquired);
    const auto during =
        heavy_leak_test::capture_snapshot("probe_pool", &pool, nullptr, nullptr, nullptr);
    const int failures_before = heavy_leak_test::failures;
    expect(!heavy_leak_test::expect_no_new_leaks(baseline, during, "probe_pool"),
           "held lease reads as a leak, not a clean stop");
    expect(heavy_leak_test::failures == failures_before + 1,
           "the probe failure is counted exactly once");
    // Reset the probe's own counter so the suite's exit code reflects real failures only.
    heavy_leak_test::failures = failures_before;
    held.release();
    const auto after =
        heavy_leak_test::capture_snapshot("probe_pool", &pool, nullptr, nullptr, nullptr);
    expect(heavy_leak_test::expect_no_new_leaks(baseline, after, "probe_pool"),
           "returning the lease restores the baseline");
}

void leaked_registrations_trip_the_assertion() {
    note_case("leak: surviving sink/watchdog registrations trip the assertion");
    appfw::PressureRegistry registry(4);
    capture_test::runtime::ManualClock clock;
    appfw::ProgressWatchdog watchdog(clock);
    const auto baseline =
        heavy_leak_test::capture_snapshot("probe_regs", nullptr, &registry, &watchdog, nullptr);

    appfw::PressureSink sink;
    sink.name = "probe_sink";
    sink.live_bytes = [] { return std::uint64_t{16}; };
    sink.relieve = [](appfw::ReclaimRung) { return std::uint64_t{0}; };
    auto registration = registry.register_sink(std::move(sink));
    expect(registration.has_value(), "probe sink registers");
    auto progress = watchdog.register_progress(
        appfw::ProgressRegistrationConfig{.name = "probe_watch", .stall_threshold_seconds = 5.0});
    expect(progress.has_value(), "probe watchdog registration accepted");

    const auto during =
        heavy_leak_test::capture_snapshot("probe_regs", nullptr, &registry, &watchdog, nullptr);
    const int failures_before = heavy_leak_test::failures;
    expect(!heavy_leak_test::expect_no_new_leaks(baseline, during, "probe_regs"),
           "surviving registrations read as leaks");
    heavy_leak_test::failures = failures_before;

    if (registration.has_value()) {
        registration->unregister();
    }
    if (progress.has_value()) {
        progress->unregister();
    }
    const auto after =
        heavy_leak_test::capture_snapshot("probe_regs", nullptr, &registry, &watchdog, nullptr);
    expect(heavy_leak_test::expect_no_new_leaks(baseline, after, "probe_regs"),
           "unregistering restores the baseline");
}

void leaked_reservation_trips_the_assertion() {
    note_case("leak: an unreleased budget reservation trips the assertion");
    HeavyBudget budget;
    budget.cpu_arena_bytes = 1000;
    appfw::HeavyBudgetTracker tracker(budget);
    const auto baseline =
        heavy_leak_test::capture_snapshot("probe_budget", nullptr, nullptr, nullptr, &tracker);
    expect(tracker.reserve(HeavyBudgetField::CpuArenaBytes, 128).has_value(), "probe reserve");
    const auto during =
        heavy_leak_test::capture_snapshot("probe_budget", nullptr, nullptr, nullptr, &tracker);
    const int failures_before = heavy_leak_test::failures;
    expect(!heavy_leak_test::expect_no_new_leaks(baseline, during, "probe_budget"),
           "unreleased reservation reads as a leak");
    heavy_leak_test::failures = failures_before;
    expect(tracker.release(HeavyBudgetField::CpuArenaBytes, 128).has_value(), "probe release");
    const auto after =
        heavy_leak_test::capture_snapshot("probe_budget", nullptr, nullptr, nullptr, &tracker);
    expect(heavy_leak_test::expect_no_new_leaks(baseline, after, "probe_budget"),
           "releasing restores the baseline");
}

} // namespace

void run_heavy_leak_cases() {
    clean_stop_returns_every_seam_to_baseline();
    leaked_lease_trips_the_assertion();
    leaked_registrations_trip_the_assertion();
    leaked_reservation_trips_the_assertion();
}

} // namespace heavy_memory_test
