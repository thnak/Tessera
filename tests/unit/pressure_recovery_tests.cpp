// SPDX-License-Identifier: MIT
//
// Automatic pressure recovery (docs/specs/heavy-memory-v1.md section 7; ADR-138 section 9.1):
// `PressureSink::resume` after de-escalation, never while the committed level is still in the
// pause zone, re-admission refusal counted with one diagnostic and retried after a quiet
// interval, reverse-relieve order one sink per tick, backoff growth/cap/flap, and the watchdog
// IdlePaused obligation while Paused.
//
// Determinism: ManualClock, hand-stepped detector ticks, fake sinks; no threads or wall clock.

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/memory_admission.hpp"
#include "tessera/appfw/pressure_detector.hpp"
#include "tessera/appfw/pressure_recovery.hpp"
#include "tessera/appfw/pressure_registry.hpp"
#include "tessera/appfw/progress_watchdog.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
namespace diag = tessera::diagnostics;

namespace {

using appfw::PressureDetector;
using appfw::PressureDetectorConfig;
using appfw::PressureLevel;
using appfw::PressureRegistry;
using appfw::PressureSink;
using appfw::PressureSinkState;
using appfw::ReclaimPriority;
using appfw::ReclaimRung;

struct RecoverySink {
    std::string name;
    std::uint64_t live = 0;
    std::uint64_t reclaimable = 0;
    ReclaimPriority priority = ReclaimPriority::P3;
    bool resume_ok = true;
    std::vector<ReclaimRung> relieved = {};
    std::vector<ReclaimRung> resumed = {};
    int resume_calls = 0;

    [[nodiscard]] std::uint64_t live_bytes() const noexcept {
        return live;
    }
    [[nodiscard]] std::uint64_t live_reclaimable() const noexcept {
        return reclaimable;
    }
};

PressureSink make_sink(RecoverySink& fake) {
    PressureSink sink;
    sink.name = fake.name;
    sink.priority = fake.priority;
    sink.live_bytes = [&fake] { return fake.live_bytes(); };
    sink.live_reclaimable_bytes = [&fake] { return fake.live_reclaimable(); };
    sink.relieve = [&fake](ReclaimRung rung) {
        fake.relieved.push_back(rung);
        return std::uint64_t{0};
    };
    sink.resume = [&fake](ReclaimRung previous) {
        ++fake.resume_calls;
        fake.resumed.push_back(previous);
        return fake.resume_ok;
    };
    return sink;
}

PressureDetectorConfig quiet_config() {
    PressureDetectorConfig config;
    config.cooldown_seconds = 1.0;
    config.refusals_to_critical = 3;
    config.deescalation_quiet_seconds = 10.0;
    return config;
}

void resumed_after_deescalation_only() {
    note_case("recovery: P3 sink resumes after de-escalation, never while elevated");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    RecoverySink fake{"ml", 900, 500, ReclaimPriority::P3, true};
    appfw::PressureRegistration* registration_ptr = nullptr;
    bool saw_resuming = false;
    PressureSink sink = make_sink(fake);
    sink.resume = [&fake, &registration_ptr, &saw_resuming](ReclaimRung previous) {
        ++fake.resume_calls;
        fake.resumed.push_back(previous);
        saw_resuming =
            registration_ptr != nullptr && registration_ptr->state() == PressureSinkState::Resuming;
        return fake.resume_ok;
    };
    auto registered = registry.register_sink(std::move(sink));
    expect(registered.has_value(), "P3 sink registers");
    appfw::PressureRegistration registration = std::move(*registered);
    registration_ptr = &registration;
    expect(registration.state() == PressureSinkState::Active, "registered sink starts Active");

    PressureDetector detector(registry, clock, scheduler, nullptr, nullptr, nullptr,
                              quiet_config());
    detector.note_refusal();
    detector.tick();
    expect(detector.level() == PressureLevel::High, "refusal commits High");
    expect(fake.relieved.size() == 1 && fake.relieved[0] == ReclaimRung::PauseAndRelease,
           "P3 High grants PauseAndRelease");
    expect(registration.state() == PressureSinkState::Paused, "sink enters Paused");

    // While the level is still in the pause zone (High, and even a Critical relieve later), no
    // resume is offered however many quiet ticks run.
    for (int tick = 0; tick < 3; ++tick) {
        detector.tick();
    }
    clock.advance(9.0);
    detector.tick();
    expect(detector.level() == PressureLevel::High, "still High inside the quiet interval");
    expect(fake.resume_calls == 0, "no resume while the level is still elevated");
    expect(registration.state() == PressureSinkState::Paused, "sink still Paused");

    // The quiet interval completes: High -> Advisory leaves the pause zone and offers resume.
    clock.advance(1.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "quiet interval steps High to Advisory");
    expect(fake.resume_calls == 1, "one resume offered on the de-escalation tick");
    expect(fake.resumed.size() == 1 && fake.resumed[0] == ReclaimRung::PauseAndRelease,
           "resume receives the pausing rung");
    expect(saw_resuming, "the callback observes Resuming while it runs");
    expect(registration.state() == PressureSinkState::Active, "successful resume returns Active");
    expect(registry.resumed() == 1 && detector.resumes() == 1, "resume counted");
    expect(registry.paused_count() == 0, "no paused sinks remain");

    // Paused at Critical (two pause-zone steps above Advisory): Critical -> High is still in the
    // pause zone and must not resume; Advisory is the first eligible level.
    detector.note_allocation_failure();
    detector.tick();
    expect(detector.level() == PressureLevel::Critical, "allocation failure commits Critical");
    expect(registration.state() == PressureSinkState::Paused, "Critical pauses again");
    const double paused_at = clock.now_seconds();
    detector.tick();
    clock.advance(10.0);
    detector.tick();
    expect(detector.level() == PressureLevel::High, "Critical de-escalates to High");
    expect(fake.resume_calls == 1, "no resume at High after a Critical pause");
    detector.tick();
    clock.advance(10.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "High de-escalates to Advisory");
    expect(fake.resume_calls == 2, "resume offered once at Advisory");
    expect(paused_at < clock.now_seconds(), "clock advanced through the quiet intervals");
    expect(registration.state() == PressureSinkState::Active, "Active after the second resume");
}

void readmission_refusal_and_retry() {
    note_case("recovery: re-admission refusal keeps Paused, counted, one diagnostic, retried");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    appfw::ResourceAdmission admission(appfw::ResourceAdmissionConfig{
        .essential_capacity_bytes = 64, .envelope_capacity_bytes = 0});
    appfw::HeavyBudgetTracker tracker(appfw::HeavyBudget{.cpu_arena_bytes = 1024});
    appfw::MemoryDeclaration declaration;
    declaration.essential_bytes = 64;
    declaration.reclaimable_bytes = 0;
    declaration.transient_peak_bytes = 64;
    declaration.priority = ReclaimPriority::P3;
    auto initial = admission.admit("ml", declaration, &tracker);
    expect(initial.has_value(), "the service starts admitted");
    appfw::AdmissionToken token = std::move(*initial);

    RecoverySink fake{"ml", 900, 500, ReclaimPriority::P3, true};
    PressureSink sink = make_sink(fake);
    sink.relieve = [&fake, &token](ReclaimRung rung) {
        fake.relieved.push_back(rung);
        if (rung == ReclaimRung::PauseAndRelease) {
            token.release(); // the paused service freed its admission slot
        }
        return std::uint64_t{0};
    };
    sink.resume = [&fake, &admission, &declaration, &tracker, &token](ReclaimRung previous) {
        ++fake.resume_calls;
        fake.resumed.push_back(previous);
        auto re_admitted = admission.admit("ml", declaration, &tracker);
        if (!re_admitted.has_value()) {
            return false;
        }
        token = std::move(*re_admitted);
        return fake.resume_ok;
    };
    auto registered = registry.register_sink(std::move(sink));
    expect(registered.has_value(), "sink registers");
    appfw::PressureRegistration registration = std::move(*registered);

    diag::Logger logger;
    diag::MemoryLogSink log_sink(16);
    logger.add_sink(log_sink);
    PressureDetector detector(registry, clock, scheduler, nullptr, &logger, nullptr,
                              quiet_config());
    detector.note_refusal();
    detector.tick();
    expect(detector.level() == PressureLevel::High, "refusal commits High");
    expect(registration.state() == PressureSinkState::Paused, "sink paused");
    expect(!token.active(), "the pause released the admission token");
    const std::size_t diagnostics_after_escalation = log_sink.records().size();
    expect(diagnostics_after_escalation == 1, "the escalation emitted its one diagnostic");
    const auto resume_refusal_diagnostics = [&log_sink] {
        std::size_t count = 0;
        for (const diag::LogRecord& record : log_sink.records()) {
            if (record.message.find("TESSERA_HEAVY_PRESSURE_RESUME_REFUSED") != std::string::npos) {
                ++count;
            }
        }
        return count;
    };

    // Another service takes the freed essential capacity: re-admission refuses.
    auto blocker = admission.admit("blocker", declaration, &tracker);
    expect(blocker.has_value(), "blocker takes the freed capacity");
    detector.tick();
    clock.advance(10.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "de-escalated to Advisory");
    expect(fake.resume_calls == 1, "resume attempted once and refused by admission");
    expect(registration.state() == PressureSinkState::Paused, "refusal keeps the sink Paused");
    expect(registry.resume_refused() == 1 && detector.resume_refusals() == 1,
           "the refusal is counted");
    expect(resume_refusal_diagnostics() == 1, "exactly one diagnostic for the refusal");
    if (resume_refusal_diagnostics() == 1) {
        const diag::LogRecord& record = log_sink.records().back();
        expect(record.message.find("TESSERA_HEAVY_PRESSURE_RESUME_REFUSED") != std::string::npos,
               "the diagnostic carries the stable code");
        expect(record.message.find("sink=ml") != std::string::npos,
               "the diagnostic names the sink (names/sizes only)");
        expect(record.message.find("backoff_seconds=") != std::string::npos,
               "the diagnostic carries the backoff size");
    }

    // Backoff defers the next offer until the quiet interval after the refusal has elapsed.
    detector.tick();
    expect(fake.resume_calls == 1, "no immediate retry");
    clock.advance(9.0);
    detector.tick();
    expect(fake.resume_calls == 1, "still deferred one second before the backoff");
    expect(detector.resume_deferred() >= 2, "deferred offers counted");

    blocker->release();
    clock.advance(1.0);
    detector.tick();
    expect(fake.resume_calls == 2, "the sink is offered again after the quiet interval");
    expect(registration.state() == PressureSinkState::Active, "retry resumes the sink");
    expect(detector.resumes() == 1, "successful retry counted");
    expect(resume_refusal_diagnostics() == 1, "no diagnostic for a successful retry");
}

void reverse_order_one_sink_per_tick_and_watchdog_idle() {
    note_case("recovery: reverse relieve order, one sink per tick, Paused watchdog IdlePaused");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    RecoverySink large{"large", 900, 500, ReclaimPriority::P3, true};
    RecoverySink small{"small", 300, 100, ReclaimPriority::P3, true};
    std::vector<std::string> relieve_order;
    std::vector<std::string> resume_order;
    const auto make_tracked = [&](RecoverySink& fake) {
        PressureSink sink = make_sink(fake);
        sink.relieve = [&fake, &relieve_order](ReclaimRung rung) {
            fake.relieved.push_back(rung);
            relieve_order.push_back(fake.name);
            return std::uint64_t{0};
        };
        sink.resume = [&fake, &resume_order](ReclaimRung previous) {
            ++fake.resume_calls;
            fake.resumed.push_back(previous);
            resume_order.push_back(fake.name);
            return fake.resume_ok;
        };
        return sink;
    };
    auto reg_large = registry.register_sink(make_tracked(large));
    auto reg_small = registry.register_sink(make_tracked(small));
    expect(reg_large.has_value() && reg_small.has_value(), "both P3 sinks register");

    (void)registry.relieve(PressureLevel::High, std::numeric_limits<std::uint64_t>::max(), 0.0);
    expect(relieve_order.size() == 2 && relieve_order[0] == "large" && relieve_order[1] == "small",
           "relieve asks largest reclaimable first");
    expect(reg_large->state() == PressureSinkState::Paused &&
               reg_small->state() == PressureSinkState::Paused,
           "both sinks paused");

    // Still in the pause zone: no candidate is eligible.
    const auto elevated = registry.resume_one(PressureLevel::High, 1.0);
    expect(elevated.outcome == appfw::PressureResumeOutcome::None && resume_order.empty(),
           "no resume while High still grants PauseAndRelease");
    const auto critical = registry.resume_one(PressureLevel::Critical, 1.0);
    expect(critical.outcome == appfw::PressureResumeOutcome::None, "no resume while Critical");

    // Reverse of the relieve order: small was asked second, so it resumes first. One sink per
    // call (the detector's one-per-tick budget).
    const auto first = registry.resume_one(PressureLevel::Advisory, 1.0);
    expect(first.resumed(), "first offer resumes a sink");
    expect(resume_order.size() == 1 && resume_order[0] == "small",
           "resume order is the reverse of relieve order");
    expect(reg_small->state() == PressureSinkState::Active &&
               reg_large->state() == PressureSinkState::Paused,
           "one sink per tick; the other stays Paused");
    const auto second = registry.resume_one(PressureLevel::Advisory, 2.0);
    expect(second.resumed(), "second offer resumes the remaining sink");
    expect(resume_order.size() == 2 && resume_order[1] == "large",
           "remaining sink resumes on the next tick");
    expect(registry.resumed() == 2 && registry.paused_count() == 0, "both active and counted");
    reg_large->unregister();
    reg_small->unregister();

    // Watchdog IdlePaused contract: a paused service sets its ProgressRegistration expectation
    // to IdlePaused (and back to Active on resume); silence while Paused is never a stall.
    appfw::ProgressWatchdog watchdog(
        clock, appfw::ProgressWatchdogConfig{.poll_period_seconds = 1.0, .capacity = 4});
    appfw::ProgressRegistrationConfig progress_config;
    progress_config.name = "ml";
    progress_config.stall_threshold_seconds = 5.0;
    progress_config.grace_seconds = 5.0;
    progress_config.stop_grace_seconds = 5.0;
    progress_config.expectation = appfw::ProgressExpectation::Active;
    auto progress_expected = watchdog.register_progress(progress_config);
    expect(progress_expected.has_value(), "progress registration");
    appfw::ProgressRegistration progress = std::move(*progress_expected);
    RecoverySink guarded{"guarded", 400, 200, ReclaimPriority::P3, true};
    PressureSink sink = make_sink(guarded);
    sink.relieve = [&guarded, &progress](ReclaimRung rung) {
        guarded.relieved.push_back(rung);
        if (rung == ReclaimRung::PauseAndRelease) {
            progress.set_expecting_progress(false);
        }
        return std::uint64_t{0};
    };
    sink.resume = [&guarded, &progress](ReclaimRung previous) {
        ++guarded.resume_calls;
        guarded.resumed.push_back(previous);
        progress.set_expecting_progress(true);
        return true;
    };
    auto guarded_reg = registry.register_sink(std::move(sink));
    expect(guarded_reg.has_value(), "guarded sink registers");
    (void)registry.relieve(PressureLevel::High, std::numeric_limits<std::uint64_t>::max(), 0.0);
    watchdog.pump(0.0);
    watchdog.pump(30.0);
    watchdog.pump(120.0);
    expect(watchdog.suspected() == 0 && watchdog.cancels_issued() == 0,
           "Paused sink stays IdlePaused: silence is not a stall");
    const auto guarded_resume = registry.resume_one(PressureLevel::Advisory, 121.0);
    expect(guarded_resume.resumed() && guarded.resume_calls == 1,
           "the guarded sink resumes through the same callback");
}

void backoff_after_failure_and_cap() {
    note_case("recovery: failed resume backoff doubles, defers, and caps");
    PressureRegistry registry(2);
    RecoverySink fake{"flaky", 500, 200, ReclaimPriority::P3, false};
    auto registered = registry.register_sink(make_sink(fake));
    expect(registered.has_value(), "sink registers");
    (void)registry.relieve(PressureLevel::High, std::numeric_limits<std::uint64_t>::max(), 0.0);

    const auto first = registry.resume_one(PressureLevel::Advisory, 0.0, 10.0, 20.0, 10.0);
    expect(first.refused() && first.backoff_seconds == 10.0, "first failure waits one base");
    expect(fake.resume_calls == 1, "first attempt happened");
    const auto deferred_1 = registry.resume_one(PressureLevel::Advisory, 9.9, 10.0, 20.0, 10.0);
    expect(deferred_1.outcome == appfw::PressureResumeOutcome::Deferred && fake.resume_calls == 1,
           "deferred inside the first backoff");
    const auto second = registry.resume_one(PressureLevel::Advisory, 10.0, 10.0, 20.0, 10.0);
    expect(second.refused() && second.backoff_seconds == 20.0, "second failure doubles to 20");
    const auto deferred_2 = registry.resume_one(PressureLevel::Advisory, 29.9, 10.0, 20.0, 10.0);
    expect(deferred_2.outcome == appfw::PressureResumeOutcome::Deferred && fake.resume_calls == 2,
           "deferred inside the doubled backoff");
    const auto third = registry.resume_one(PressureLevel::Advisory, 30.0, 10.0, 20.0, 10.0);
    expect(third.refused() && third.backoff_seconds == 20.0, "backoff stays capped at 20");
    const auto deferred_3 = registry.resume_one(PressureLevel::Advisory, 49.0, 10.0, 20.0, 10.0);
    expect(deferred_3.outcome == appfw::PressureResumeOutcome::Deferred && fake.resume_calls == 3,
           "still capped, still deferred");
    const auto fourth = registry.resume_one(PressureLevel::Advisory, 50.0, 10.0, 20.0, 10.0);
    expect(fourth.refused() && fourth.backoff_seconds == 20.0, "fourth refusal stays at cap");
    expect(registry.resume_refused() == 4 && registry.resumed() == 0,
           "every refusal counted on the registry");
    expect(fake.resume_calls == 4, "callback invoked once per elapsed backoff");
}

void empty_resume_keeps_app_explicit_only() {
    note_case("recovery: an empty resume callback is never offered (today's behaviour)");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(2);
    RecoverySink fake{"legacy", 700, 300, ReclaimPriority::P3, true};
    PressureSink sink = make_sink(fake);
    sink.resume = nullptr; // no automatic recovery registered
    auto registered = registry.register_sink(std::move(sink));
    expect(registered.has_value(), "legacy sink registers");
    appfw::PressureRegistration registration = std::move(*registered);
    diag::Logger logger;
    diag::MemoryLogSink log_sink(16);
    logger.add_sink(log_sink);
    PressureDetector detector(registry, clock, scheduler, nullptr, &logger, nullptr,
                              quiet_config());
    detector.note_refusal();
    detector.tick();
    expect(detector.level() == PressureLevel::High, "High pauses the legacy sink");
    expect(registration.state() == PressureSinkState::Paused, "legacy sink Paused");
    detector.tick();
    clock.advance(10.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "de-escalated to Advisory");
    expect(fake.resume_calls == 0, "no automatic resume offered without a callback");
    expect(registry.resumed() == 0 && registry.resume_refused() == 0 &&
               detector.resume_refusals() == 0,
           "no resume or refusal counted for an empty callback");
    expect(registration.state() == PressureSinkState::Paused,
           "an empty callback leaves the sink Paused (app-explicit path)");
    // The app explicit override still clears Paused.
    registration.mark_active();
    expect(registration.state() == PressureSinkState::Active, "mark_active clears Paused");
}

void backoff_after_flap() {
    note_case("recovery: a re-pause shortly after resume delays the next resume");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    RecoverySink fake{"flapper", 900, 500, ReclaimPriority::P3, true};
    auto registered = registry.register_sink(make_sink(fake));
    expect(registered.has_value(), "sink registers");
    appfw::PressureRegistration registration = std::move(*registered);
    PressureDetector detector(registry, clock, scheduler, nullptr, nullptr, nullptr,
                              quiet_config());

    // t=0: pause at High; t=10: de-escalate to Advisory and resume successfully.
    detector.note_refusal();
    detector.tick();
    expect(detector.level() == PressureLevel::High, "High commits");
    detector.tick();
    clock.advance(10.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "Advisory after quiet");
    expect(fake.resume_calls == 1 && registration.state() == PressureSinkState::Active,
           "first resume succeeds");

    // t=11: a fresh refusal re-pauses 1 s after the resume (inside the flap window).
    clock.advance(1.0);
    detector.note_refusal();
    detector.tick();
    expect(detector.level() == PressureLevel::High, "re-paused at High");
    expect(registration.state() == PressureSinkState::Paused, "Paused again after flap");
    detector.tick();

    // t=21: High -> Advisory de-escalates, but the flap backoff is 2*base (due at t=31).
    clock.advance(10.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "second de-escalation lands at Advisory");
    expect(fake.resume_calls == 1, "the flap defers the immediate resume");
    clock.advance(9.0);
    detector.tick();
    expect(fake.resume_calls == 1, "still deferred one second before the flap backoff ends");
    expect(detector.resume_deferred() >= 1, "deferred offer counted");
    clock.advance(1.0);
    detector.tick();
    expect(fake.resume_calls == 2, "resumed once the flap backoff elapsed");
    expect(registration.state() == PressureSinkState::Active, "Active after the delayed resume");
    expect(detector.resumes() == 2, "both successful resumes counted");
}

} // namespace

void run_pressure_recovery_cases() {
    resumed_after_deescalation_only();
    readmission_refusal_and_retry();
    reverse_order_one_sink_per_tick_and_watchdog_idle();
    backoff_after_failure_and_cap();
    backoff_after_flap();
    empty_resume_keeps_app_explicit_only();
}

} // namespace heavy_memory_test
