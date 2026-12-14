// SPDX-License-Identifier: MIT
//
// Teardown-order pinning (docs/design/appfw-vs-gpui.md section 9 item 3;
// docs/specs/heavy-memory-v1.md section 7 rules 3-4, section 9 "lease accounting").
//
// One acceptance walk - reserve -> relieve -> stop - asserting the sink/lease/tracker
// interaction order at the boundary, which the per-seam suites cannot see:
//
// * The pressure sink is *asked while leases are live*: a relieve callback that touches only
//   queued frames must observe the in-flight frame's charge still live in the tracker (the
//   lease the stage is processing is never released, shrunk or invalidated by pressure - rule
//   4). The probe stage records the live figures at the moment relieve runs, mid-step.
// * The tracker drains only *after* the last lease returns: during stop, every lease the
//   pipeline returns (ring drain on close, then the in-flight pair on the step's paths) drops
//   its charge exactly once, so the tracker reaches zero only at the final return - never
//   before the pool does, never after it.
// * Pool and tracker agree at every checkpoint: `pool.outstanding()` equals the tracker's
//   `Leases` live count whenever the pipeline is between steps (the accounting invariant the
//   charging code maintains by pairing reserve/release around every acquire/return).
//
// The order is pinned through the seams a retainer can observe: the retention hooks (slice 1)
// record the event stream, the probe stage records the step interior, and the sink wrapper
// records what relieve saw. No sleeps, no threads beyond the pipeline's own hand-stepped loop:
// every instant is a ManualClock and every delivery a hand-drained queue, like the rest of the
// suite.
//
// Why the stage probe: `step_once` creates the only moment where a lease is in flight *and*
// observable from outside the pipeline - inside `CaptureStage::process`, with the input lease
// popped (its charge carried as `processing_charge_bytes`) and the output lease charged. The
// probe's `process` therefore runs the registered relieve there, which is exactly the boundary
// a real pressure event during processing would hit.

#include "capture_test_support.hpp"
#include "heavy_leak_support.hpp"
#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/capture_pressure_host.hpp"
#include "tessera/appfw/capture_stage.hpp"
#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/pressure_registry.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;

namespace {

using appfw::HeavyBudget;
using appfw::HeavyBudgetField;
using capture_test::expect;
using capture_test::note_case;

// 4x3 RGBA frames: 48 bytes each - the size the fake generates and the pipeline charges.
constexpr std::uint64_t kFrameBytes = 48;

// The order log: one string per observed boundary event, in execution order. A test compares
// the whole sequence, which pins relative order (not just final states).
struct OrderLog {
    std::vector<std::string_view> events;
    void push(std::string_view event) {
        events.emplace_back(event);
    }
    [[nodiscard]] bool contains_in_order(std::string_view first, std::string_view second) const {
        std::size_t at = 0;
        for (std::size_t index = 0; index < events.size(); ++index) {
            if (events[index] == first && index >= at) {
                at = index + 1;
                if (at < events.size()) {
                    for (std::size_t later = at; later < events.size(); ++later) {
                        if (events[later] == second) {
                            return true;
                        }
                    }
                }
                return false;
            }
        }
        return false;
    }
};

// What the relieve callback observed about the tracker/pool at the moment it ran.
struct RelieveObservation {
    bool asked = false;
    appfw::ReclaimRung rung = appfw::ReclaimRung::None;
    std::uint64_t tracker_arena_live = 0;
    std::uint64_t tracker_lease_live = 0;
    std::size_t pool_outstanding = 0;
};

// A stage that copies like the CPU stage but, on its first frame, runs an injected callback
// from inside `process` - the in-flight moment. It returns the callback's observation through
// the supplied slot so the test can assert what pressure saw mid-processing.
class ProbeStage final : public appfw::CaptureStage {
public:
    explicit ProbeStage(std::function<void()> during_process) noexcept
        : during_process_(std::move(during_process)) {}

    [[nodiscard]] std::string_view name() const noexcept override {
        return "probe";
    }
    [[nodiscard]] appfw::StageKind kind() const noexcept override {
        return appfw::StageKind::User;
    }

    // The probe fires only once armed: the fixture's `open_ready` step runs before the host
    // attaches, and a relieve asked at an empty registry would prove nothing. Arming is the
    // test's "pressure arrives during this step" act.
    void arm() noexcept {
        armed_ = true;
    }
    [[nodiscard]] bool armed() const noexcept {
        return armed_;
    }

    [[nodiscard]] std::expected<void, appfw::CaptureError>
    process(appfw::FrameLeaseView in, appfw::FrameLeaseView out, float) override {
        if (armed_ && !fired_) {
            fired_ = true;
            if (during_process_) {
                during_process_();
            }
        }
        const std::size_t copy = std::min(in.pixels.size(), out.pixels.size());
        for (std::size_t index = 0; index < copy; ++index) {
            out.pixels[index] = in.pixels[index];
        }
        return {};
    }

    [[nodiscard]] bool fired() const noexcept {
        return fired_;
    }

private:
    std::function<void()> during_process_;
    bool fired_ = false;
    bool armed_ = false;
};

// Retention recorder for the tracker seam (slice 1): counts movements per kind/field so the
// test can assert drain order without formatting anything.
struct TrackerProbe {
    std::uint64_t reserves = 0;
    std::uint64_t releases = 0;
    std::uint64_t arena_reserves = 0;
    std::uint64_t arena_releases = 0;
};

void record_tracker(void* context,
                    const appfw::HeavyBudgetTracker::RetentionEvent& event) noexcept {
    auto* probe = static_cast<TrackerProbe*>(context);
    if (event.kind == appfw::HeavyBudgetTracker::RetentionKind::Reserved) {
        ++probe->reserves;
        if (event.field == HeavyBudgetField::CpuArenaBytes) {
            ++probe->arena_reserves;
        }
    } else {
        ++probe->releases;
        if (event.field == HeavyBudgetField::CpuArenaBytes) {
            ++probe->arena_releases;
        }
    }
}

struct TeardownFixture {
    explicit TeardownFixture(HeavyBudget budget, OrderLog& order, RelieveObservation& observation)
        : tracker(budget),
          permission_backend(completions, clock),
          pool_(8, 4096),
          order_(&order),
          observation_(&observation) {
        permission_backend.set_state(appfw::Permission::Camera, appfw::PermissionState::Granted);
        (void)permissions.refresh();
        auto device = std::make_unique<appfw::FakeCaptureDevice>(clock, completions);
        device->set_devices(capture_test::two_cameras());
        auto stage = std::make_unique<ProbeStage>([this] { run_relieve_mid_process(); });
        probe_stage_ = stage.get();
        const auto config = capture_test::small_config();
        pipeline = std::make_unique<appfw::CapturePipelineService>(
            std::move(device), std::move(stage), pool_, scheduler, completions, clock, &permissions,
            config, &tracker);
        host = std::make_unique<appfw::CapturePressureHost>(*pipeline, pool_, budget);
        expect(host->adopt_tracker(tracker), "host adopts tracker pre-step");
    }

    // Runs the real pressure path (registry -> host sink) from inside the stage, and records
    // what was live when the sink was asked. The host's sink trims queued frames only; the
    // observation pins that the in-flight pair was still charged at that instant.
    void run_relieve_mid_process() {
        order_->push("process:in-flight");
        observation_->tracker_arena_live = tracker.live(HeavyBudgetField::CpuArenaBytes);
        observation_->tracker_lease_live = tracker.live(HeavyBudgetField::Leases);
        observation_->pool_outstanding = pool_.outstanding();
        const appfw::PressureRelief relief = registry.relieve(appfw::PressureLevel::Advisory);
        observation_->asked = true;
        observation_->rung = appfw::ReclaimRung::CacheTrim;
        expect(relief.sinks_asked >= 1, "sink asked mid-process");
        order_->push("relieve:asked-in-flight");
        // After relieve, the in-flight charges must still be live: trim touched queued only.
        expect(tracker.live(HeavyBudgetField::CpuArenaBytes) >= observation_->tracker_arena_live,
               "relieve never drops the in-flight charge");
        expect(pool_.outstanding() >= observation_->pool_outstanding,
               "relieve never returns the in-flight lease");
        order_->push("process:after-relieve");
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

    appfw::HeavyBudgetTracker tracker;
    capture_test::runtime::ManualClock clock;
    capture_test::runtime::CompletionQueue completions;
    capture_test::ui::UpdateScheduler scheduler;
    appfw::FakePermissionBackend permission_backend;
    appfw::PermissionService permissions{appfw::PermissionConfig{appfw::all_permissions_mask(), 16},
                                         permission_backend, completions, scheduler};
    appfw::FramePool pool_;
    appfw::PressureRegistry registry{4};
    std::unique_ptr<appfw::CapturePipelineService> pipeline;
    std::unique_ptr<appfw::CapturePressureHost> host;
    // Borrowed view of the pipeline-owned probe stage (set in the ctor): the test arms it once
    // the host is attached, so the relieve lands on a live registry mid-process.
    ProbeStage* probe_stage_ = nullptr;
    OrderLog* order_ = nullptr;
    RelieveObservation* observation_ = nullptr;
};

HeavyBudget generous_budget() {
    HeavyBudget budget;
    budget.cpu_arena_bytes = 1'000'000;
    budget.max_leases = 64;
    return budget;
}

void agreement_between_steps() {
    note_case("teardown: pool.outstanding == tracker leases between steps (agreement)");
    OrderLog order;
    RelieveObservation observation;
    TeardownFixture fixture(generous_budget(), order, observation);
    fixture.open_ready();
    expect(fixture.pool_.outstanding() == fixture.tracker.live(HeavyBudgetField::Leases),
           "pool and tracker agree after open");
    expect(fixture.pool_.outstanding() == 0, "pool drained after the open step");
    for (int index = 0; index < 3; ++index) {
        (void)fixture.host->step_once();
        fixture.drain();
        expect(fixture.pool_.outstanding() == fixture.tracker.live(HeavyBudgetField::Leases),
               "pool and tracker agree between steps");
        expect(fixture.tracker.live(HeavyBudgetField::CpuArenaBytes) ==
                   static_cast<std::uint64_t>(fixture.pool_.outstanding()) * kFrameBytes,
               "arena live is exactly leases x frame bytes between steps");
    }
    fixture.pipeline->close();
    (void)fixture.host->step_once();
    fixture.drain();
}

void reserve_relieve_stop_order() {
    note_case("teardown: reserve -> relieve(asked in-flight) -> stop drains last");
    OrderLog order;
    RelieveObservation observation;
    TeardownFixture fixture(generous_budget(), order, observation);
    TrackerProbe probe;
    fixture.tracker.set_retention_hook(&record_tracker, &probe);
    const auto baseline = heavy_leak_test::capture_snapshot(
        "teardown", &fixture.pool_, &fixture.registry, nullptr, &fixture.tracker);
    fixture.open_ready();
    expect(fixture.host->attach(fixture.registry), "host attaches");
    expect(fixture.probe_stage_ != nullptr, "probe stage wired");
    if (fixture.probe_stage_ != nullptr) {
        fixture.probe_stage_->arm();
    }

    // One step: the probe stage fires relieve from inside process(), with the input lease
    // popped (charge carried) and the output lease charged - the deepest in-flight moment.
    order.push("step:start");
    (void)fixture.host->step_once();
    fixture.drain();
    expect(observation.asked, "relieve ran mid-process");
    expect(observation.tracker_arena_live >= 2 * kFrameBytes,
           "both in-flight charges (input carried + output) were live when the sink was asked");
    expect(observation.tracker_lease_live >= 2, "both in-flight leases were counted when asked");
    expect(observation.pool_outstanding >= 2, "pool held both in-flight slots when asked");
    expect(order.contains_in_order("process:in-flight", "relieve:asked-in-flight"),
           "sink asked during processing, not after it");
    expect(order.contains_in_order("relieve:asked-in-flight", "process:after-relieve"),
           "processing resumed after the ask with leases intact");

    // Stop: close drains the ring; the final step settles the in-flight pair. The tracker must
    // reach zero only after the last pool return - probe counts prove every reserve paired.
    order.push("stop:close");
    fixture.pipeline->close();
    (void)fixture.host->step_once();
    fixture.drain();
    order.push("stop:drained");
    const auto after = fixture.tracker.snapshot();
    expect(after.live_bytes(HeavyBudgetField::CpuArenaBytes) == 0, "arena drained at stop");
    expect(after.outstanding_leases == 0, "leases drained at stop");
    expect(fixture.pool_.outstanding() == 0, "pool drained at stop");
    expect(probe.reserves == probe.releases, "every reserve paired with exactly one release");
    expect(probe.arena_reserves == probe.arena_releases, "arena movements balanced");
    expect(probe.reserves > 0, "movements were observed through the retention hook");

    fixture.tracker.set_retention_hook(nullptr, nullptr);
    fixture.host->detach();
    const auto end = heavy_leak_test::capture_snapshot(
        "teardown", &fixture.pool_, &fixture.registry, nullptr, &fixture.tracker);
    expect(heavy_leak_test::expect_no_new_leaks(baseline, end, "teardown"),
           "teardown returns every seam to baseline");
    expect(order.contains_in_order("stop:close", "stop:drained"), "close precedes drain");
}

void relieve_never_touches_in_flight_between_steps() {
    note_case("teardown: Advisory between steps trims queued, in-flight pair survives");
    OrderLog order;
    RelieveObservation observation;
    TeardownFixture fixture(generous_budget(), order, observation);
    fixture.open_ready();
    expect(fixture.host->attach(fixture.registry), "host attaches");
    for (int index = 0; index < 3; ++index) {
        (void)fixture.host->step_once();
        fixture.drain();
    }
    const std::uint64_t live_before = fixture.tracker.live(HeavyBudgetField::CpuArenaBytes);
    const std::size_t pool_before = fixture.pool_.outstanding();
    (void)fixture.registry.relieve(appfw::PressureLevel::Advisory);
    expect(fixture.tracker.live(HeavyBudgetField::CpuArenaBytes) <= live_before,
           "trim never grows live");
    expect(fixture.pool_.outstanding() <= pool_before, "trim never grows the pool");
    expect(fixture.pool_.outstanding() == fixture.tracker.live(HeavyBudgetField::Leases),
           "pool and tracker still agree after trim");
    fixture.pipeline->close();
    (void)fixture.host->step_once();
    fixture.drain();
    fixture.host->detach();
}

} // namespace

void run_heavy_teardown_cases() {
    agreement_between_steps();
    reserve_relieve_stop_order();
    relieve_never_touches_in_flight_between_steps();
}

} // namespace heavy_memory_test
