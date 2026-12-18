// SPDX-License-Identifier: MIT
//
// `CapturePressureHost` + the pipeline's budget charging (docs/specs/heavy-memory-v1.md
// sections 4, 7; section 9 "pressure response with fake pools" and "lease accounting").
//
// What this asserts, and why each one matters:
//
// * Budgeted pipeline end-to-end: with a tracker attached, open+steps charge
//   `cpu_arena_bytes`/`max_leases` and every return path (process, drop, close) releases them -
//   clean stop returns both counters to zero (section 9 lease accounting).
// * Refusal as value+metric: a budget one slot short refuses with `budget_exceeded` in the
//   pipeline's error observable, a counted rejection, and the pipeline keeps running (section
//   4.3, section 9 "budget refusal").
// * The ladder: Advisory trims queued frames (in-flight untouched), High shrinks the cap,
//   Critical degrades (stops stepping); automatic recovery uses the sink `resume` callback and
//   `resume()` stays the app override (section 7 rules 3-5, ADR-138 section 9.1).
// * Compat: a pipeline with no tracker behaves exactly as before (pool bound only, no error
//   code) - the capture suite pins the rest.

#include "capture_test_support.hpp"
#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/capture_pressure_host.hpp"
#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/pressure_recovery.hpp"
#include "tessera/appfw/pressure_registry.hpp"

#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;

namespace {

using appfw::CapturePipelineConfig;
using appfw::HeavyBudget;
using appfw::HeavyBudgetField;
using appfw::PressureLevel;
using appfw::PressureRegistry;

using capture_test::expect;
using capture_test::note_case;

CapturePipelineConfig host_config() {
    CapturePipelineConfig config;
    config.pool_capacity = 8;
    config.pool_max_frame_bytes = 4096;
    config.ring_capacity = 4;
    config.command_queue_depth = 4;
    config.metrics_min_interval_seconds = 0.25;
    return config;
}

// A budgeted fixture: the tracker is built first so the pipeline can charge it, the host adopts
// it before the first step, and everything is destroyed pipeline-first (host before tracker).
struct HostFixture {
    explicit HostFixture(HeavyBudget budget)
        : tracker(budget),
          permission_backend(completions, clock),
          pool_(8, 4096) {
        permission_backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Granted);
        (void)permissions.refresh();
        auto device = std::make_unique<appfw::FakeCaptureDevice>(clock, completions);
        device->set_devices(capture_test::two_cameras());
        fake_ = device.get();
        const CapturePipelineConfig config = host_config();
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
    appfw::FakeCaptureDevice* fake_ = nullptr;
    std::unique_ptr<appfw::CapturePipelineService> pipeline;
    std::unique_ptr<appfw::CapturePressureHost> host;
};

HeavyBudget generous_budget() {
    HeavyBudget budget;
    budget.cpu_arena_bytes = 1'000'000;
    budget.max_leases = 64;
    return budget;
}

void budgeted_pipeline_charges_and_balances() {
    note_case("host: budgeted pipeline charges arena+leases, clean stop returns to zero");
    HostFixture fixture(generous_budget());
    fixture.open_ready();
    // Several frames through the fake (frames_to_generate defaults to one per poll; step enough
    // times to exercise process + drop paths).
    for (int index = 0; index < 6; ++index) {
        (void)fixture.host->step_once();
        fixture.drain();
    }
    const auto mid = fixture.tracker.snapshot();
    expect(mid.peak_bytes > 0, "arena was charged during steps");
    expect(mid.outstanding_leases == 0, "no lease outstanding between steps");
    expect(fixture.pool_.outstanding() == 0, "pool drained between steps");

    fixture.close_and_drain();
    const auto end = fixture.tracker.snapshot();
    expect(end.live_bytes(HeavyBudgetField::CpuArenaBytes) == 0,
           "arena returns to zero at clean stop");
    expect(end.outstanding_leases == 0, "leases return to zero at clean stop");
    expect(end.allocations_rejected == 0, "generous budget refuses nothing");
}

void budget_refusal_is_value_and_pipeline_continues() {
    note_case("host: one-slot-short budget refuses as budget_exceeded, pipeline keeps running");
    HeavyBudget tight;
    tight.cpu_arena_bytes = 4096; // one 4x3 RGBA frame is 48 bytes; the lease cap binds first
    tight.max_leases = 1;         // ring lease + output lease = 2 needed at once
    HostFixture fixture(tight);
    fixture.open_ready();
    // First step: on_frame charges the ring lease (1), the output lease charge refuses (cap 1)
    // -> budget_exceeded, counted drop, pipeline still Ready.
    (void)fixture.host->step_once();
    fixture.drain();
    expect(fixture.pipeline->error().get().code == "budget_exceeded",
           "refusal lands in the error observable");
    expect(fixture.tracker.snapshot().allocations_rejected >= 1, "refusal counted");
    expect(fixture.pipeline->current_state() == appfw::CaptureStateKind::Ready,
           "pipeline keeps running on its drop policy");
    // And it is balanced afterwards: the refused frame's charges were refunded.
    fixture.close_and_drain();
    const auto end = fixture.tracker.snapshot();
    expect(end.live_bytes(HeavyBudgetField::CpuArenaBytes) == 0, "arena balanced after refusal");
    expect(end.outstanding_leases == 0, "leases balanced after refusal");
}

void pressure_ladder_trim_shrink_degrade() {
    note_case("host: Advisory trims, High shrinks cap, Critical degrades; resume recovers");
    HostFixture fixture(generous_budget());
    fixture.open_ready();
    PressureRegistry registry(4);
    expect(fixture.host->attach(registry), "host attaches to the registry");
    expect(registry.sink_count() == 1, "host sink registered");

    // Queue frames without processing them all: generate several frames, step once (processes
    // what it can), then ask Advisory - the queued head is trimmed, budget released.
    for (int index = 0; index < 3; ++index) {
        (void)fixture.host->step_once();
        fixture.drain();
    }
    const std::uint64_t live_before = fixture.host->live_arena_bytes();
    (void)registry.relieve(PressureLevel::Advisory);
    expect(fixture.host->live_arena_bytes() <= live_before, "trim never grows live");
    expect(!fixture.host->degraded(), "Advisory does not degrade");
    expect(fixture.pool_.outstanding() == fixture.tracker.live(HeavyBudgetField::Leases),
           "pool and tracker agree after trim");

    // The matrix (this host declares P3): High grants PauseAndRelease, whose accounting half
    // here is the cap shrink toward live plus the degrade. The pre-matrix level ladder shrank
    // without degrading at High; the matrix row supersedes it for P3 (P2 is the shrink-only
    // declaration). Resume before Critical so the Critical rung is exercised on a live host.
    const std::uint64_t cap_before = fixture.tracker.budget().cpu_arena_bytes;
    (void)registry.relieve(PressureLevel::High);
    expect(fixture.tracker.budget().cpu_arena_bytes <= cap_before,
           "High (PauseAndRelease) never raises the arena cap");
    expect(fixture.host->degraded(), "High degrades a P3 host (the matrix rung)");
    fixture.host->resume();
    expect(!fixture.host->degraded(), "resume after High restores stepping");

    (void)registry.relieve(PressureLevel::Critical);
    expect(fixture.host->degraded(), "Critical degrades");
    const std::size_t processed_while_degraded = fixture.host->step_once();
    expect(processed_while_degraded == 0, "degraded host does not step the pipeline");

    fixture.host->resume();
    expect(!fixture.host->degraded(), "resume is the explicit recovery");
    fixture.close_and_drain();
    fixture.host->detach();
    const auto end = fixture.tracker.snapshot();
    expect(end.live_bytes(HeavyBudgetField::CpuArenaBytes) == 0, "balanced after the full ladder");
    expect(end.outstanding_leases == 0, "leases balanced after the full ladder");
}

void automatic_resume_callback_and_explicit_override() {
    note_case("host: automatic sink resume callback; explicit resume() remains the override");
    HostFixture fixture(generous_budget());
    fixture.open_ready();
    PressureRegistry registry(4);
    expect(fixture.host->attach(registry), "host attaches");
    (void)registry.relieve(PressureLevel::High, std::numeric_limits<std::uint64_t>::max(), 1.0);
    expect(fixture.host->degraded(), "High degrades the host");
    expect(registry.paused_count() == 1, "the host sink is Paused in the registry");

    // The registry's automatic recovery calls the same sink callback the detector offers after
    // de-escalation; CapturePressureHost resumes through it.
    const auto automatic = registry.resume_one(PressureLevel::Advisory, 2.0, 10.0, 80.0, 10.0);
    expect(automatic.resumed(), "the host's automatic resume callback returns active");
    expect(!fixture.host->degraded(), "the host resumes stepping");
    expect(registry.paused_count() == 0, "the registration is Active again");

    // Explicit app override still works while the registry thinks the sink is Paused, and
    // clears that state so no later automatic offer fires.
    (void)registry.relieve(PressureLevel::Critical, std::numeric_limits<std::uint64_t>::max(), 3.0);
    expect(fixture.host->degraded(), "Critical degrades again");
    expect(registry.paused_count() == 1, "Paused again before the override");
    fixture.host->resume();
    expect(!fixture.host->degraded(), "explicit resume is the app override");
    expect(registry.paused_count() == 0, "the override clears the registry Pause state");
    fixture.close_and_drain();
    fixture.host->detach();
}

void explicit_trim_and_shrink_helpers() {
    note_case("host: trim_queued frees bytes; shrink_arena_to floors at live");
    HostFixture fixture(generous_budget());
    fixture.open_ready();
    for (int index = 0; index < 4; ++index) {
        (void)fixture.host->step_once();
        fixture.drain();
    }
    const std::uint64_t live_now = fixture.host->live_arena_bytes();
    // Shrink below live is floored at live: the cap never goes under what is outstanding.
    const std::uint64_t cap = fixture.host->shrink_arena_to(1);
    expect(cap == (live_now == 0 ? std::uint64_t{1} : live_now),
           "shrink floors at live (or installs the target when nothing is live)");
    expect(fixture.tracker.budget().cpu_arena_bytes >= fixture.host->live_arena_bytes(),
           "cap never below live");
    const std::uint64_t freed = fixture.host->trim_queued();
    expect(freed <= 4096, "trim freed at most the queued frames' bytes");
    fixture.close_and_drain();
}

void host_ctor_refuses_undeclared_budget() {
    note_case("host: all-zero budget refused at the ctor boundary (undeclared case)");
    HostFixture fixture(generous_budget());
    bool threw = false;
    try {
        appfw::CapturePressureHost bad(*fixture.pipeline, fixture.pool_, HeavyBudget{});
        (void)bad;
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "all-zero budget throws invalid_argument at construction");
}

void mid_relieve_back_pointer_unregister() {
    note_case("host: sink detaches mid-pass via back-pointer; no dangling call");
    HostFixture fixture(generous_budget());
    fixture.open_ready();
    PressureRegistry registry(4);
    expect(fixture.host->attach(registry), "host attaches");
    // Unregister via the host's own detach (the same back-pointer the registration holds) from
    // inside a wrapper sink's callback is exercised by the pressure suite; here the survival
    // property is: detach during a running pass never calls the detached sink again.
    expect(registry.sink_count() == 1, "one sink registered");
    fixture.host->detach();
    expect(registry.sink_count() == 0, "detach removes the sink");
    const auto relief = registry.relieve(PressureLevel::Advisory);
    expect(relief.sinks_asked == 0, "detached host sink never called");
    fixture.close_and_drain();
}

void dropped_queued_counts_in_ring_metrics() {
    note_case("host: trimmed queued frames count in the pipeline ring metrics (dropped)");
    HostFixture fixture(generous_budget());
    fixture.open_ready();
    const std::uint64_t dropped_before = fixture.pipeline->ring_dropped();
    // Queue several frames without stepping them all, then trim.
    for (int index = 0; index < 3; ++index) {
        (void)fixture.host->step_once();
        fixture.drain();
    }
    const std::uint64_t freed = fixture.host->trim_queued();
    const std::uint64_t dropped_after = fixture.pipeline->ring_dropped();
    // Every trimmed frame was already counted as dropped at eviction or is counted now; the
    // count never decreases, and a nonzero trim implies at least one drop was booked.
    expect(dropped_after >= dropped_before, "dropped count never decreases across trim");
    if (freed > 0) {
        expect(dropped_after > dropped_before, "trimmed frames book a drop");
    }
    fixture.close_and_drain();
}

void unbudgeted_pipeline_unchanged() {
    note_case("host: no tracker attached -> pool bound only, no budget_exceeded");
    // The capture fixture builds its pipeline with a null tracker (the pre-Stage-2 shape); a
    // run here must behave exactly as the capture suite pins: frames process, no refusal code.
    capture_test::Fixture fixture;
    fixture.open_ready("cam-front");
    (void)fixture.step(4);
    expect(fixture.svc().error().get().code != "budget_exceeded",
           "unbudgeted pipeline never reports budget_exceeded");
    expect(fixture.pool().outstanding() == fixture.svc().pool_outstanding(),
           "pool accounting unchanged without a tracker");
}

} // namespace

void run_capture_pressure_host_cases() {
    budgeted_pipeline_charges_and_balances();
    budget_refusal_is_value_and_pipeline_continues();
    pressure_ladder_trim_shrink_degrade();
    automatic_resume_callback_and_explicit_override();
    explicit_trim_and_shrink_helpers();
    host_ctor_refuses_undeclared_budget();
    mid_relieve_back_pointer_unregister();
    dropped_queued_counts_in_ring_metrics();
    unbudgeted_pipeline_unchanged();
}

} // namespace heavy_memory_test
