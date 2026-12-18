// SPDX-License-Identifier: MIT
//
// `PressureDetector` contract (docs/specs/heavy-memory-v1.md sections 4.3 and 7): the automatic
// escalation table, the cooldown storm rule, producer-thread marshalling through the completion
// queue, de-escalation after a quiet interval, and the one structured diagnostic per escalation.
//
// Determinism: `ManualClock` for every instant, a hand-drained `CompletionQueue` for delivery,
// a fake sink for the registry - no thread, no sleep, no wall clock. The producer-thread case
// uses a real thread bounded by a latch join, the capture suite's threaded-path shape.

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/pressure_detector.hpp"
#include "tessera/appfw/pressure_registry.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
namespace diag = tessera::diagnostics;

namespace {

using appfw::HeavyBudget;
using appfw::HeavyBudgetField;
using appfw::PressureDetector;
using appfw::PressureDetectorConfig;
using appfw::PressureLevel;
using appfw::PressureRegistry;
using appfw::PressureSink;

struct FakeSink {
    std::string name;
    std::uint64_t live = 0;
    std::uint64_t release = 0;
    std::vector<appfw::ReclaimRung> asked_rungs = {};

    [[nodiscard]] std::uint64_t live_bytes() const noexcept {
        return live;
    }
};

PressureSink make_sink(FakeSink& fake) {
    PressureSink sink;
    sink.name = fake.name;
    sink.live_bytes = [&fake] { return fake.live_bytes(); };
    sink.relieve = [&fake](appfw::ReclaimRung rung) {
        fake.asked_rungs.push_back(rung);
        const std::uint64_t released = fake.release;
        fake.live -= released;
        fake.release = 0;
        return released;
    };
    return sink;
}

void direct_os_hint_relieve_once() {
    note_case("detector: OS hint -> Advisory relieve once (direct mode)");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"svc", 500, 500};
    auto reg = registry.register_sink(make_sink(fake));
    expect(reg.has_value(), "the sink registers");

    PressureDetector detector(registry, clock, scheduler);
    expect(!detector.level().has_value(), "no level before any signal");
    expect(detector.level_cell().get() == "none", "the level cell seeds none");

    detector.on_os_hint();
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "the hint maps to Advisory");
    expect(fake.asked_rungs.size() == 1 && fake.asked_rungs[0] == appfw::ReclaimRung::CacheTrim,
           "one Advisory relieve");
    expect(detector.escalations() == 1, "one escalation counted");
    expect(detector.level_cell().get() == "advisory", "the level cell follows the commit");
    expect(detector.live_bytes_cell().get() == 0, "the live cell reads the post-relieve total");

    // A second hint at the same level is not a second relieve: the ladder only steps up.
    detector.on_os_hint();
    detector.tick();
    expect(fake.asked_rungs.size() == 1, "a repeat hint at the same level relieves nothing");
    expect(detector.escalations() == 1, "no duplicate escalation counted");
}

void direct_os_hint_levels_map_directly() {
    note_case("detector: OS hint level maps directly to Advisory/High/Critical");
    using tessera::hal::MemoryPressureLevel;
    struct Case {
        MemoryPressureLevel hint;
        PressureLevel expected;
    };
    const Case cases[] = {
        {MemoryPressureLevel::Advisory, PressureLevel::Advisory},
        {MemoryPressureLevel::High, PressureLevel::High},
        {MemoryPressureLevel::Critical, PressureLevel::Critical},
    };
    for (const Case& item : cases) {
        runtime::ManualClock clock;
        tessera::ui::UpdateScheduler scheduler;
        PressureRegistry registry(4);
        PressureDetector detector(registry, clock, scheduler);
        detector.on_os_hint(item.hint);
        detector.tick();
        expect(detector.level() == item.expected,
               "the OS hint level maps directly to the detector's PressureLevel");
        expect(detector.escalations() == 1, "one escalation for the leveled hint");
    }
    // Strongest staged hint wins one tick; a lower level after a higher one never steps down.
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    PressureDetector detector(registry, clock, scheduler);
    detector.on_os_hint(MemoryPressureLevel::Advisory);
    detector.on_os_hint(MemoryPressureLevel::Critical);
    detector.on_os_hint(MemoryPressureLevel::High);
    detector.tick();
    expect(detector.level() == PressureLevel::Critical, "the strongest staged hint wins");
    detector.on_os_hint(MemoryPressureLevel::Advisory);
    detector.tick();
    expect(detector.level() == PressureLevel::Critical,
           "a weaker hint never steps the committed level down");
    expect(appfw::pressure_level_from_hint(static_cast<MemoryPressureLevel>(200)) ==
               PressureLevel::Advisory,
           "an out-of-range level decodes as Advisory");
}

void direct_refusal_escalates_high_then_critical() {
    note_case("detector: single refusal -> High; repeated refusals -> Critical");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"svc", 900, 100};
    auto reg = registry.register_sink(make_sink(fake));
    expect(reg.has_value(), "the sink registers");

    PressureDetectorConfig config;
    config.cooldown_seconds = 5.0;
    config.refusals_to_critical = 3;
    PressureDetector detector(registry, clock, scheduler, nullptr, nullptr, nullptr, config);
    appfw::HeavyBudgetTracker tracker(HeavyBudget{.cpu_arena_bytes = 1000});
    detector.observe_tracker(tracker);

    // First refusal: spec section 7 names a refusal High.
    const auto result_1 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 600);
    expect(result_1.has_value(), "the first 600 against a 1000 cap fits");
    const auto refused = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 600);
    expect(!refused.has_value(), "the second 600 against a 1000 cap refuses");
    detector.tick();
    expect(detector.level() == PressureLevel::High, "a refusal escalates to High");
    expect(fake.asked_rungs.size() == 1 && fake.asked_rungs[0] == appfw::ReclaimRung::CacheTrim,
           "one High relieve");

    // A refusal inside the cooldown counts but relieves nothing new (the count is below the
    // critical threshold, so the level-step is not yet owed).
    const auto result_2 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 600);
    expect(!result_2.has_value(), "600 more against a full 1000 cap refuses");
    detector.tick();
    expect(fake.asked_rungs.size() == 1, "the cooldown suppresses the early refusal's relieve");
    expect(detector.refusals_observed() == 2, "suppressed refusals still count");

    // The storm crosses the critical count (3 in the window): the Critical level-step is owed
    // immediately - the cooldown bounds one relieve per level-step, and a burst that proves the
    // service still cannot allocate after a High relieve does not wait out the clock.
    const auto result_3 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 600);
    expect(!result_3.has_value(), "the third 600 refuses too");
    detector.tick();
    expect(detector.level() == PressureLevel::Critical, "repeated refusals escalate to Critical");
    expect(fake.asked_rungs.size() == 2 && fake.asked_rungs[1] == appfw::ReclaimRung::CacheTrim,
           "one Critical relieve for the crossed threshold");
    expect(detector.refusals_observed() == 3, "every refusal counted");

    detector.unobserve_tracker(tracker);
}

void invalid_amount_never_escalates() {
    note_case("detector: InvalidAmount refusal (zero reserve) does not escalate");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"svc", 100, 100};
    auto reg = registry.register_sink(make_sink(fake));
    expect(reg.has_value(), "the sink registers");

    PressureDetector detector(registry, clock, scheduler);
    appfw::HeavyBudgetTracker tracker(HeavyBudget{.cpu_arena_bytes = 1000});
    detector.observe_tracker(tracker);

    const auto bad = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 0);
    expect(!bad.has_value(), "a zero reserve refuses");
    detector.tick();
    expect(!detector.level().has_value(), "a caller-bug refusal escalates nothing");
    expect(fake.asked_rungs.empty(), "no relieve for an InvalidAmount");
    expect(detector.refusals_observed() == 0, "the hook never fires for InvalidAmount");
    detector.unobserve_tracker(tracker);
}

void allocation_failure_is_critical() {
    note_case("detector: allocation-failure note -> Critical");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"svc", 100, 100};
    auto reg = registry.register_sink(make_sink(fake));
    expect(reg.has_value(), "the sink registers");

    PressureDetector detector(registry, clock, scheduler);
    detector.note_allocation_failure();
    detector.tick();
    expect(detector.level() == PressureLevel::Critical, "an alloc failure is Critical");
    expect(fake.asked_rungs.size() == 1, "one Critical relieve");
}

void producer_thread_marshals_through_queue() {
    note_case("detector: producer-thread refusal marshals - no inline relieve");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"svc", 900, 100};
    auto reg = registry.register_sink(make_sink(fake));
    expect(reg.has_value(), "the sink registers");

    runtime::CompletionQueue queue;
    appfw::HeavyBudgetTracker tracker(HeavyBudget{.cpu_arena_bytes = 1000});
    PressureDetector detector(registry, clock, scheduler, &queue);
    detector.observe_tracker(tracker);
    const auto result_4 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 900);
    expect(result_4.has_value(), "900 against a 1000 cap fits");

    std::atomic<bool> refused_done{false};
    std::thread producer([&] {
        const auto result_5 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 600);
        expect(!result_5.has_value(), "the producer reserve refuses (cap nearly full)");
        refused_done.store(true, std::memory_order_release);
    });
    producer.join();
    expect(refused_done.load(std::memory_order_acquire), "the producer refused and exited");

    // Nothing has relieved yet: the signal is staged behind the completion queue.
    expect(fake.asked_rungs.empty(), "no relieve ran on the producer thread");
    expect(!detector.level().has_value(), "no level committed before the drain");
    expect(detector.pending_signals() == 1, "one signal staged");
    expect(detector.completions_posted() == 1, "one coalesced completion posted");

    // A second producer refusal inside the same beat posts nothing new (post-once).
    const auto result_6 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 600);
    expect(!result_6.has_value(), "the second refusal also refuses");
    expect(detector.completions_posted() == 1, "post-once: the storm posts one completion");
    expect(detector.pending_signals() == 2, "both refusals staged");

    const std::size_t ran = queue.run(16);
    expect(ran >= 1, "the drain ran");
    expect(detector.level() == PressureLevel::High, "the drain committed High");
    expect(fake.asked_rungs.size() == 1, "exactly one relieve for the storm");
    expect(detector.pending_signals() == 0, "staging cleared by the drain");
    detector.unobserve_tracker(tracker);
}

void deescalation_after_quiet_and_live_drop() {
    note_case("detector: quiet interval + live drop steps the level down one rung at a time");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"svc", 800, 800};
    auto reg = registry.register_sink(make_sink(fake));
    expect(reg.has_value(), "the sink registers");

    PressureDetectorConfig config;
    config.cooldown_seconds = 1.0;
    config.refusals_to_critical = 3;
    config.deescalation_quiet_seconds = 10.0;
    config.soft_ceiling_live_bytes = 500;
    PressureDetector detector(registry, clock, scheduler, nullptr, nullptr, nullptr, config);

    detector.note_allocation_failure();
    detector.tick();
    expect(detector.level() == PressureLevel::Critical, "Critical committed");
    expect(fake.live == 0, "the sink released under Critical");

    // Hysteresis: the quiet interval runs from the first signal-free tick. Live is below the
    // ceiling, but 5 s of quiet is not 10 s: no step down yet (no instant bounce).
    detector.tick();
    clock.advance(5.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Critical, "no step-down before the quiet interval");

    // One rung per full quiet interval (the interval re-arms after each step).
    clock.advance(6.0);
    detector.tick();
    expect(detector.level() == PressureLevel::High, "one rung down after the quiet interval");
    detector.tick();
    clock.advance(11.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "a second rung down");
    detector.tick();
    clock.advance(11.0);
    detector.tick();
    expect(!detector.level().has_value(), "past Advisory reads Normal");
    expect(detector.level_cell().get() == "none", "the cell returns to none");
    expect(detector.deescalations() == 3, "three counted de-escalation steps");
}

void deescalation_blocked_above_soft_ceiling() {
    note_case("detector: live above the soft ceiling blocks de-escalation");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"svc", 900, 0};
    auto reg = registry.register_sink(make_sink(fake));
    expect(reg.has_value(), "the sink registers");

    PressureDetectorConfig config;
    config.cooldown_seconds = 1.0;
    config.deescalation_quiet_seconds = 5.0;
    config.soft_ceiling_live_bytes = 500;
    PressureDetector detector(registry, clock, scheduler, nullptr, nullptr, nullptr, config);

    detector.on_os_hint();
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory, "Advisory committed");

    clock.advance(30.0);
    detector.tick();
    expect(detector.level() == PressureLevel::Advisory,
           "still above the ceiling: no step-down no matter how long the quiet runs");
    expect(detector.live_bytes_cell().get() == 900, "the live cell carries the registry total");
}

void refusal_emits_one_structured_diagnostic() {
    note_case("detector: a refusal escalation emits exactly one diagnostic (names/sizes only)");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"svc", 900, 100};
    auto reg = registry.register_sink(make_sink(fake));
    expect(reg.has_value(), "the sink registers");

    diag::Logger logger;
    diag::MemoryLogSink sink(16);
    logger.add_sink(sink);
    diag::MetricsRegistry metrics;
    appfw::HeavyBudgetTracker tracker(HeavyBudget{.cpu_arena_bytes = 1000});

    PressureDetectorConfig config;
    config.cooldown_seconds = 5.0;
    PressureDetector detector(registry, clock, scheduler, nullptr, &logger, &metrics, config);
    detector.observe_tracker(tracker);
    const auto result_7 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 900);
    expect(result_7.has_value(), "900 against a 1000 cap fits");
    const auto result_8 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 600);
    expect(!result_8.has_value(), "the next 600 refuses");
    detector.tick();

    expect(detector.level() == PressureLevel::High, "the refusal escalated");
    expect(detector.diagnostics_emitted() == 1, "one diagnostic emitted");
    expect(sink.records().size() == 1, "the sink captured exactly one record");
    if (sink.records().size() == 1) {
        const diag::LogRecord& record = sink.records().front();
        expect(record.level == diag::LogLevel::Warn, "the diagnostic is a warning");
        expect(record.category == diag::LogCategory::Memory, "in the memory category");
        expect(record.message.find("TESSERA_HEAVY_PRESSURE") != std::string::npos,
               "the message carries the stable code");
        expect(record.message.find("budget_refusal") != std::string::npos,
               "the message names the signal");
        expect(record.message.find("high") != std::string::npos, "the message names the level");
        expect(record.message.find("live_bytes=") != std::string::npos,
               "the message carries sizes, not payload");
    }
    // The metrics half (section 4.3's metric): the escalation counter moved exactly once.
    std::uint64_t counted = 0;
    for (const auto& sample : metrics.snapshot()) {
        if (sample.name == "heavy.pressure.escalations") {
            counted = sample.value;
        }
    }
    expect(counted == 1, "the escalations metric counted the escalation");

    // A cooldown-suppressed refusal writes no second line.
    const auto result_9 = tracker.reserve(HeavyBudgetField::CpuArenaBytes, 600);
    expect(!result_9.has_value(), "still full: refuses, and stays suppressed");
    detector.tick();
    expect(sink.records().size() == 1, "a suppressed refusal emits no extra diagnostic");
    detector.unobserve_tracker(tracker);
}

void relieve_at_verb() {
    note_case("detector: relieve_at asks now and commits; unknown level refuses");
    runtime::ManualClock clock;
    tessera::ui::UpdateScheduler scheduler;
    PressureRegistry registry(4);
    FakeSink fake{"svc", 300, 300};
    auto reg = registry.register_sink(make_sink(fake));
    expect(reg.has_value(), "the sink registers");

    PressureDetector detector(registry, clock, scheduler);
    expect(detector.relieve_at("high"), "the high verb is recognized");
    expect(fake.asked_rungs.size() == 1 && fake.asked_rungs[0] == appfw::ReclaimRung::CacheTrim,
           "the verb relieved at High");
    expect(detector.level() == PressureLevel::High, "the verb commits the level");
    expect(!detector.relieve_at("panic"), "an unknown level refuses");
    expect(fake.asked_rungs.size() == 1, "the refused verb relieved nothing");
}

} // namespace

void run_pressure_detector_cases() {
    direct_os_hint_relieve_once();
    direct_os_hint_levels_map_directly();
    direct_refusal_escalates_high_then_critical();
    invalid_amount_never_escalates();
    allocation_failure_is_critical();
    producer_thread_marshals_through_queue();
    deescalation_after_quiet_and_live_drop();
    deescalation_blocked_above_soft_ceiling();
    refusal_emits_one_structured_diagnostic();
    relieve_at_verb();
}

} // namespace heavy_memory_test
