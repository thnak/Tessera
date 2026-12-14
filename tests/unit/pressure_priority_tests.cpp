// SPDX-License-Identifier: MIT
//
// Reclaim-priority ordering and hysteresis (docs/specs/heavy-memory-v1.md section 7): the
// level x priority matrix, P0-never-asked, stop-at-sufficient, the P4 second pass, and the
// detector's no-bounce hysteresis (flap and headroom-short scenarios) under `ManualClock`.
//
// Determinism: manual clock, fake sinks recording rungs, no threads, no sleeps.

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/memory_admission.hpp"
#include "tessera/appfw/pressure_detector.hpp"
#include "tessera/appfw/pressure_registry.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;

namespace {

using appfw::PressureLevel;
using appfw::PressureRegistry;
using appfw::PressureSink;
using appfw::ReclaimPriority;
using appfw::ReclaimRung;

struct PrioritySink {
    std::string name;
    std::uint64_t live = 0;
    std::uint64_t reclaimable = 0;
    std::uint64_t release_per_ask = 0;
    ReclaimPriority priority = ReclaimPriority::P1;
    bool restartable = false;
    std::vector<ReclaimRung> asked = {};

    [[nodiscard]] std::uint64_t live_bytes() const noexcept {
        return live;
    }
    [[nodiscard]] std::uint64_t live_reclaimable() const noexcept {
        return reclaimable;
    }
};

PressureSink make_sink(PrioritySink& fake, std::vector<std::string>* order) {
    PressureSink sink;
    sink.name = fake.name;
    sink.priority = fake.priority;
    sink.restartable = fake.restartable;
    sink.live_bytes = [&fake] { return fake.live_bytes(); };
    sink.live_reclaimable_bytes = [&fake] { return fake.live_reclaimable(); };
    sink.relieve = [&fake, order](ReclaimRung rung) {
        fake.asked.push_back(rung);
        if (order != nullptr) {
            order->push_back(fake.name);
        }
        const std::uint64_t released = fake.release_per_ask;
        fake.live -= released <= fake.live ? released : fake.live;
        fake.reclaimable -= released <= fake.reclaimable ? released : fake.reclaimable;
        return released;
    };
    return sink;
}

void matrix_is_total_and_exact() {
    note_case("priority: the level x priority matrix, cell by cell");
    using appfw::reclaim_rung_for;
    expect(reclaim_rung_for(PressureLevel::Advisory, ReclaimPriority::P0) == ReclaimRung::None,
           "P0/Advisory none");
    expect(reclaim_rung_for(PressureLevel::High, ReclaimPriority::P0) == ReclaimRung::None,
           "P0/High none");
    expect(reclaim_rung_for(PressureLevel::Critical, ReclaimPriority::P0) == ReclaimRung::None,
           "P0/Critical none");
    expect(reclaim_rung_for(PressureLevel::Critical, ReclaimPriority::P1) == ReclaimRung::CacheTrim,
           "P1 trims at every level");
    expect(reclaim_rung_for(PressureLevel::Advisory, ReclaimPriority::P2) == ReclaimRung::CacheTrim,
           "P2 trims at Advisory");
    expect(reclaim_rung_for(PressureLevel::High, ReclaimPriority::P2) == ReclaimRung::BufferShrink,
           "P2 shrinks buffers at High");
    expect(reclaim_rung_for(PressureLevel::Critical, ReclaimPriority::P2) ==
               ReclaimRung::BufferShrink,
           "P2 shrinks buffers at Critical (never pauses)");
    expect(reclaim_rung_for(PressureLevel::Advisory, ReclaimPriority::P3) == ReclaimRung::CacheTrim,
           "P3 trims only at Advisory");
    expect(reclaim_rung_for(PressureLevel::High, ReclaimPriority::P3) ==
               ReclaimRung::PauseAndRelease,
           "P3 pauses at High");
    expect(reclaim_rung_for(PressureLevel::Advisory, ReclaimPriority::P4) == ReclaimRung::CacheTrim,
           "P4 trims only at Advisory");
    expect(reclaim_rung_for(PressureLevel::High, ReclaimPriority::P4) ==
               ReclaimRung::PauseAndRelease,
           "P4 first pass pauses at High (unload is second-pass)");
    expect(reclaim_rung_for(PressureLevel::Critical, ReclaimPriority::P4) == ReclaimRung::Unload,
           "P4 unloads first-pass at Critical");
}

void p0_never_asked_and_registration_validates_p4() {
    note_case("priority: P0 never invoked at any level; P4 without restartable refused");
    PressureRegistry registry(8);
    PrioritySink p0{"essential-only", 1000, 0, 1000, ReclaimPriority::P0, false};
    PrioritySink p1{"cache", 500, 500, 500, ReclaimPriority::P1, false};
    auto reg0 = registry.register_sink(make_sink(p0, nullptr));
    auto reg1 = registry.register_sink(make_sink(p1, nullptr));
    expect(reg0.has_value() && reg1.has_value(), "both register");
    expect(registry.total_live_bytes() == 1500, "P0 bytes count in totals");

    for (const PressureLevel level :
         {PressureLevel::Advisory, PressureLevel::High, PressureLevel::Critical}) {
        p1.live = 500;
        p1.reclaimable = 500;
        p1.release_per_ask = 500;
        const auto relief = registry.relieve(level);
        expect(p0.asked.empty(), "P0 is never asked at any level");
        expect(relief.sinks_total == 2, "totals include the P0 sink");
        expect(relief.sinks_asked == 1, "only the eligible sink was asked");
    }

    PrioritySink bad_p4{"bad-p4", 100, 100, 100, ReclaimPriority::P4, false};
    const auto refused = registry.register_sink(make_sink(bad_p4, nullptr));
    expect(!refused.has_value() && refused.error() == appfw::PressureRegistrationError::InvalidSink,
           "P4 without restartable refuses as invalid");
    PrioritySink good_p4{"good-p4", 100, 100, 100, ReclaimPriority::P4, true};
    const auto admitted = registry.register_sink(make_sink(good_p4, nullptr));
    expect(admitted.has_value(), "P4 with restartable admits");

    // Admission carries the same validation (the declaration axis).
    appfw::ResourceAdmission manager;
    appfw::MemoryDeclaration bad;
    bad.essential_bytes = 10;
    bad.priority = ReclaimPriority::P4;
    bad.restartable = false;
    const auto refused_admission = manager.admit("bad", bad);
    expect(!refused_admission.has_value() &&
               refused_admission.error().kind == appfw::AdmissionErrorKind::InvalidDeclaration,
           "admission refuses P4 without restartable the same way");
    bad.restartable = true;
    expect(manager.admit("bad", bad).has_value(), "the opt-in declaration admits");
}

void ordering_and_stop_at_sufficient() {
    note_case("priority: P1<P2<P3<P4, largest-reclaimable tie-break, early stop");
    PressureRegistry registry(8);
    std::vector<std::string> order;
    PrioritySink p4{"p4", 400, 400, 400, ReclaimPriority::P4, true};
    PrioritySink p2_small{"p2-small", 900, 100, 100, ReclaimPriority::P2, false};
    PrioritySink p3{"p3", 300, 300, 300, ReclaimPriority::P3, false};
    PrioritySink p2_big{"p2-big", 200, 800, 800, ReclaimPriority::P2, false};
    // Registration order is scrambled on purpose: the ask order must not follow it.
    auto r4 = registry.register_sink(make_sink(p4, &order));
    auto r2s = registry.register_sink(make_sink(p2_small, &order));
    auto r3 = registry.register_sink(make_sink(p3, &order));
    auto r2b = registry.register_sink(make_sink(p2_big, &order));
    expect(r4.has_value() && r2s.has_value() && r3.has_value() && r2b.has_value(), "all register");

    // Needed 850: P2-big (800 reclaimable - wait: tie-break is reclaimable, p2-big declares
    // 800 reclaimable against live 200; the reclaimable figure is what the sink reports,
    // and ordering follows it) releases 800, then p2-small 100 -> 900 >= 850 stops before
    // P3/P4 are asked. Within P1..P4, priority dominates: P2s before P3 before P4.
    const auto relief = registry.relieve(PressureLevel::High, 850);
    expect(order.size() == 2 && order[0] == "p2-big" && order[1] == "p2-small",
           "largest reclaimable first within priority; P3/P4 unasked");
    expect(relief.released_bytes == 900, "released sums to the stop");
    expect(relief.sinks_asked == 2 && relief.sinks_total == 4,
           "asked vs total distinguish honestly");
    expect(relief.stopped_early, "the stop rule ended the pass");
    expect(p3.asked.empty() && p4.asked.empty(), "later priorities were not asked");

    // Ask-everyone wrapper: every eligible sink, in priority order.
    order.clear();
    p2_big.live = 200;
    p2_big.reclaimable = 800;
    p2_big.release_per_ask = 0;
    p2_small.live = 900;
    p2_small.reclaimable = 100;
    p2_small.release_per_ask = 0;
    p3.live = 300;
    p3.reclaimable = 300;
    p3.release_per_ask = 0;
    p4.live = 400;
    p4.reclaimable = 400;
    p4.release_per_ask = 0;
    const auto all = registry.relieve(PressureLevel::High);
    // The wrapper's need is unreachable (UINT64_MAX), so at High the P4 second pass runs too:
    // pass order is P2-big, P2-small, P3, P4(pause), P4(unload).
    expect(order.size() == 5 && order[0] == "p2-big" && order[1] == "p2-small" &&
               order[2] == "p3" && order[3] == "p4" && order[4] == "p4",
           "priority order P2<P3<P4 with reclaimable tie-break (no P1 registered)");
    expect(!all.stopped_early, "the wrapper never reports an early stop");
    expect(p4.asked.size() == 2 && p4.asked[0] == ReclaimRung::PauseAndRelease &&
               p4.asked[1] == ReclaimRung::Unload,
           "P4 at High with an unmet unreachable need unloads on the second pass");
}

void p4_second_pass_and_critical_unload() {
    note_case("priority: P4 unloads at High only on a short second pass; at Critical at once");
    PressureRegistry registry(4);
    PrioritySink first{"p3-first", 100, 100, 100, ReclaimPriority::P3, false};
    PrioritySink unloadable{"p4", 500, 500, 500, ReclaimPriority::P4, true};
    auto r1 = registry.register_sink(make_sink(first, nullptr));
    auto r4 = registry.register_sink(make_sink(unloadable, nullptr));
    expect(r1.has_value() && r4.has_value(), "both register");

    // High, need 200: P3 releases 100, P4 pauses-and-releases 500 -> met. No unload.
    const auto high_met = registry.relieve(PressureLevel::High, 200);
    expect(high_met.released_bytes == 600, "the first pass met the need");
    expect(unloadable.asked.size() == 1 && unloadable.asked[0] == ReclaimRung::PauseAndRelease,
           "P4 paused, did not unload");

    // High, need unreachable in pass one: P3 100 + P4 pause 500 = 600 < 1000 -> second pass
    // unloads P4.
    first.live = 100;
    first.reclaimable = 100;
    first.release_per_ask = 100;
    unloadable.live = 500;
    unloadable.reclaimable = 500;
    unloadable.release_per_ask = 500;
    unloadable.asked.clear();
    const auto high_short = registry.relieve(PressureLevel::High, 1000);
    expect(unloadable.asked.size() == 2 && unloadable.asked[0] == ReclaimRung::PauseAndRelease &&
               unloadable.asked[1] == ReclaimRung::Unload,
           "P4 unloads on the second pass when still short");
    expect(high_short.sinks_asked == 3, "P3 + both P4 asks counted");

    // Critical: P4 unloads on the first pass, no pause first.
    unloadable.asked.clear();
    unloadable.live = 500;
    unloadable.reclaimable = 500;
    unloadable.release_per_ask = 500;
    const auto critical = registry.relieve(PressureLevel::Critical, 1000);
    expect(unloadable.asked.size() == 1 && unloadable.asked[0] == ReclaimRung::Unload,
           "P4 unloads first-pass at Critical");
    expect(critical.released_bytes >= 500, "the unload released");
}

void essential_accounting_unmoved_by_relieve() {
    note_case("priority: relieve releases reclaimable only; essential accounting unmoved");
    appfw::ResourceAdmission manager(appfw::ResourceAdmissionConfig{
        .essential_capacity_bytes = 1024, .envelope_capacity_bytes = 8192});
    appfw::MemoryDeclaration declaration;
    declaration.essential_bytes = 128;
    declaration.reclaimable_bytes = 384;
    declaration.transient_peak_bytes = 128;
    declaration.priority = ReclaimPriority::P2;
    declaration.budget.cpu_arena_bytes = 512;
    auto tracker = appfw::ResourceAdmission::make_tracker(declaration);
    auto token = manager.admit("svc", declaration, tracker.get());
    expect(token.has_value(), "admits");

    // The sink releases reclaimable (tracker arena above the essential floor): live falls by
    // exactly what was released, admitted essential and headroom never move.
    expect(tracker->reserve(appfw::HeavyBudgetField::CpuArenaBytes, 400).has_value(),
           "the service holds its working set");
    PressureRegistry registry(4);
    PressureSink sink;
    sink.name = "svc";
    sink.priority = ReclaimPriority::P2;
    sink.live_bytes = [tracker = tracker.get()] {
        return tracker->live(appfw::HeavyBudgetField::CpuArenaBytes);
    };
    sink.live_reclaimable_bytes = [tracker = tracker.get()] {
        const std::uint64_t live = tracker->live(appfw::HeavyBudgetField::CpuArenaBytes);
        constexpr std::uint64_t kEssentialFloor = 128;
        return live > kEssentialFloor ? live - kEssentialFloor : 0;
    };
    sink.relieve = [tracker = tracker.get()](ReclaimRung) {
        const std::uint64_t before = tracker->live(appfw::HeavyBudgetField::CpuArenaBytes);
        constexpr std::uint64_t kEssentialFloor = 128;
        const std::uint64_t reclaimable = before > kEssentialFloor ? before - kEssentialFloor : 0;
        const auto released = tracker->release(appfw::HeavyBudgetField::CpuArenaBytes, reclaimable);
        return released.has_value() ? reclaimable : std::uint64_t{0};
    };
    auto reg = registry.register_sink(std::move(sink));
    expect(reg.has_value(), "the sink registers");

    const auto headroom_before = manager.essential_headroom_bytes();
    const auto relief = registry.relieve(PressureLevel::High, 100000);
    expect(relief.released_bytes == 272, "only the reclaimable portion was released");
    expect(tracker->live(appfw::HeavyBudgetField::CpuArenaBytes) == 128,
           "live sits exactly at the essential floor");
    expect(manager.essential_headroom_bytes() == headroom_before,
           "essential headroom unmoved by the relieve");
    expect(manager.totals().admitted_essential_bytes == 128, "admitted essential unmoved");
}

void hysteresis_flap_does_not_bounce() {
    note_case("hysteresis: hint -> relieve -> immediate alloc success does NOT return to Normal");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    PrioritySink fake{"svc", 500, 500, 500, ReclaimPriority::P1, false};
    auto reg = registry.register_sink(make_sink(fake, nullptr));
    expect(reg.has_value(), "the sink registers");

    appfw::PressureDetectorConfig config;
    config.cooldown_seconds = 1.0;
    config.deescalation_quiet_seconds = 10.0;
    config.normal_ceiling_live_bytes = 2000;
    appfw::PressureDetector detector(registry, clock, scheduler, nullptr, nullptr, nullptr, config);

    detector.on_os_hint();
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "hint commits Advisory");
    expect(detector.transitions() == 1, "one transition counted");

    // The immediate alloc success (the flap): live is now 0, well under the ceiling — but the
    // quiet interval has not run, so the state must stay Advisory. No instant bounce.
    detector.tick();
    clock.advance(3.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory,
           "relieved + alloc succeeds still stays Advisory inside the quiet interval");
    expect(detector.transitions() == 1, "no bounce transition counted");

    // A fresh hint inside the quiet window breaks the interval (signals absent is required).
    detector.on_os_hint();
    detector.tick();
    clock.advance(9.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory,
           "a hint inside the window restarts the quiet clock");
    detector.tick();
    clock.advance(10.0);
    detector.tick();
    expect(!detector.level().has_value(), "a full quiet interval + headroom returns to Normal");
    expect(detector.deescalations() == 1, "one counted de-escalation");
}

void hysteresis_headroom_short_stays_elevated() {
    note_case("hysteresis: quiet but headroom-short stays elevated until live falls");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    PrioritySink fake{"svc", 5000, 5000, 0, ReclaimPriority::P1, false};
    auto reg = registry.register_sink(make_sink(fake, nullptr));
    expect(reg.has_value(), "the sink registers");

    appfw::PressureDetectorConfig config;
    config.cooldown_seconds = 1.0;
    config.deescalation_quiet_seconds = 5.0;
    config.normal_ceiling_live_bytes = 1000;
    appfw::PressureDetector detector(registry, clock, scheduler, nullptr, nullptr, nullptr, config);

    detector.on_os_hint();
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "Advisory committed");

    // Long quiet, but live (5000) exceeds the normal ceiling (1000): stays elevated.
    detector.tick();
    clock.advance(60.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory,
           "headroom-short stays elevated however long the quiet runs");

    // Live falls under the ceiling: this tick starts the quiet clock under headroom (the
    // interval was blocked, not running), and one full quiet interval later it steps down.
    fake.live = 500;
    fake.reclaimable = 500;
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory,
           "headroom restored starts the quiet clock, does not bounce instantly");
    clock.advance(6.0);
    detector.tick();
    expect(!detector.level().has_value(), "quiet + headroom returns to Normal");
}

} // namespace

void run_pressure_priority_cases() {
    matrix_is_total_and_exact();
    p0_never_asked_and_registration_validates_p4();
    ordering_and_stop_at_sufficient();
    p4_second_pass_and_critical_unload();
    essential_accounting_unmoved_by_relieve();
    hysteresis_flap_does_not_bounce();
    hysteresis_headroom_short_stays_elevated();
}

} // namespace heavy_memory_test
