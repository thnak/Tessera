// SPDX-License-Identifier: MIT
//
// `ProgressWatchdog` contract (docs/specs/heavy-memory-v1.md section 7's tail): the
// suspected -> cancel -> abandoned ladder per stall episode, idle-paused honesty, and the
// quarantine accounting rule (a stuck `ServiceThread` body keeps its scope slot).
//
// Determinism: `ManualClock` for every instant, explicit `pump()` calls, a hand-drained
// completion queue for the polling path. The stuck-thread case mirrors the S1 pattern (condition
// variable released by the test at the end; atomics only, no sleeps).

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/progress_watchdog.hpp"
#include "tessera/appfw/service.hpp"
#include "tessera/appfw/service_thread.hpp"
#include "tessera/appfw/task_scope.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
namespace diag = tessera::diagnostics;

namespace {

using appfw::ProgressExpectation;
using appfw::ProgressRegistrationConfig;
using appfw::ProgressWatchdog;
using appfw::ProgressWatchdogConfig;
using appfw::StallState;

struct CancelRecorder {
    std::atomic<int> calls{0};
};

void count_cancel(void* context) noexcept {
    static_cast<CancelRecorder*>(context)->calls.fetch_add(1, std::memory_order_seq_cst);
}

bool never_finished(void*) noexcept {
    return false;
}

void suspected_then_cancel_after_grace() {
    note_case("watchdog: silence past threshold suspects; silence past grace cancels once");
    runtime::ManualClock clock;
    ProgressWatchdog watchdog(clock);
    CancelRecorder recorder;
    runtime::CancellationSource source;

    auto reg = watchdog.register_progress(ProgressRegistrationConfig{
        .name = "capture-loop",
        .stall_threshold_seconds = 5.0,
        .grace_seconds = 5.0,
        .stop_grace_seconds = 10.0,
        .expectation = ProgressExpectation::Active,
        .finished = &never_finished,
        .cancel_action = &count_cancel,
        .cancel_context = &recorder,
        .cancel_source = &source,
    });
    expect(reg.has_value(), "the registration registers");
    if (!reg) {
        return;
    }

    reg->note_progress();
    watchdog.pump(0.0);
    expect(reg->state() == StallState::Healthy, "progress reads healthy");

    watchdog.pump(4.0);
    expect(reg->state() == StallState::Healthy, "below the threshold reads healthy");

    watchdog.pump(6.0);
    expect(reg->state() == StallState::Suspected, "past the threshold suspects");
    expect(watchdog.suspected() == 1, "one suspected episode counted");
    expect(recorder.calls.load() == 0, "no cancel yet");

    watchdog.pump(10.0);
    expect(reg->state() == StallState::Suspected, "inside the grace still suspected");

    watchdog.pump(12.0);
    expect(reg->state() == StallState::Cancelling, "past the grace cancels cooperatively");
    expect(recorder.calls.load() == 1, "the cancel action fired once");
    expect(source.token().cancelled(), "the linked source cancelled");
    expect(source.token().reason() == runtime::CancelReason::Watchdog,
           "the reason names the watchdog, not a caller deadline");
    expect(watchdog.cancels_issued() == 1, "one cancel counted");

    // Still silent: no second cancel in the same episode (idempotent per episode).
    watchdog.pump(14.0);
    expect(recorder.calls.load() == 1, "the cancel fires once per episode");

    // Progress clears the episode: healthy again, and a fresh silence re-suspects from zero.
    reg->note_progress();
    watchdog.pump(15.0);
    expect(reg->state() == StallState::Healthy, "progress clears the episode");
    watchdog.pump(21.0);
    expect(reg->state() == StallState::Suspected, "a new silence suspects anew");
    expect(watchdog.suspected() == 2, "the second episode counted");
}

void progress_during_grace_clears_episode() {
    note_case("watchdog: progress during the grace clears the episode - cancel never fires");
    runtime::ManualClock clock;
    ProgressWatchdog watchdog(clock);
    CancelRecorder recorder;

    auto reg = watchdog.register_progress(ProgressRegistrationConfig{
        .name = "inference",
        .stall_threshold_seconds = 5.0,
        .grace_seconds = 5.0,
        .stop_grace_seconds = 10.0,
        .cancel_action = &count_cancel,
        .cancel_context = &recorder,
    });
    expect(reg.has_value(), "the registration registers");
    if (!reg) {
        return;
    }
    watchdog.pump(0.0);
    watchdog.pump(6.0);
    expect(reg->state() == StallState::Suspected, "suspected before the grace");

    reg->note_progress(3);
    watchdog.pump(8.0);
    expect(reg->state() == StallState::Healthy, "units progress clears the suspect");
    watchdog.pump(20.0);
    expect(recorder.calls.load() == 0, "the cancel never fired");

    // The units stamp alone (no sequence bump since) also counts as progress at the next tick:
    // note_progress(units) bumps both, so simulate a units-only producer by noting units then
    // letting several ticks pass - silence is measured from the last observed progress.
    reg->note_progress(5);
    watchdog.pump(26.0);
    expect(reg->state() == StallState::Healthy, "fresh units progress reads healthy");
    expect(reg->units_total() == 8, "units accumulated");
}

void abandoned_after_stop_grace_stays_accounted() {
    note_case("watchdog: still unfinished past the stop grace -> Abandoned, still accounted");
    runtime::ManualClock clock;
    ProgressWatchdog watchdog(clock);
    CancelRecorder recorder;

    auto reg = watchdog.register_progress(ProgressRegistrationConfig{
        .name = "stuck-stage",
        .stall_threshold_seconds = 2.0,
        .grace_seconds = 2.0,
        .stop_grace_seconds = 3.0,
        .cancel_action = &count_cancel,
        .cancel_context = &recorder,
    });
    expect(reg.has_value(), "the registration registers");
    if (!reg) {
        return;
    }
    watchdog.pump(0.0);
    watchdog.pump(3.0);
    expect(reg->state() == StallState::Suspected, "suspected");
    watchdog.pump(6.0);
    expect(reg->state() == StallState::Cancelling, "cancelling");
    watchdog.pump(10.0);
    expect(reg->state() == StallState::Abandoned, "abandoned past the stop grace");
    expect(watchdog.abandoned() == 1, "one abandonment counted");
    expect(reg->abandoned_episodes() == 1, "the registration records its quarantine");
    expect(watchdog.registration_count() == 1, "the registration stays accounted");
    expect(recorder.calls.load() == 1, "cancel fired once on the way down");

    // Abandoned is silent thereafter (one diagnostic per episode), until progress or unregister.
    watchdog.pump(30.0);
    expect(watchdog.abandoned() == 1, "no repeat abandonment while abandoned");

    reg->note_progress();
    watchdog.pump(31.0);
    expect(reg->state() == StallState::Healthy, "late progress still clears a quarantine");
}

void idle_paused_never_stalls() {
    note_case("watchdog: an idle-paused registration never stalls; resume re-bases the clock");
    runtime::ManualClock clock;
    ProgressWatchdog watchdog(clock);
    CancelRecorder recorder;

    auto reg = watchdog.register_progress(ProgressRegistrationConfig{
        .name = "capture-waiting",
        .stall_threshold_seconds = 5.0,
        .grace_seconds = 5.0,
        .stop_grace_seconds = 10.0,
        .expectation = ProgressExpectation::IdlePaused,
        .cancel_action = &count_cancel,
        .cancel_context = &recorder,
    });
    expect(reg.has_value(), "the registration registers");
    if (!reg) {
        return;
    }
    watchdog.pump(0.0);
    watchdog.pump(600.0);
    expect(reg->state() == StallState::Healthy, "ten idle minutes suspect nothing");
    expect(recorder.calls.load() == 0, "no cancel while paused");

    // Resume: the full threshold runs from the resume tick, not from the paused age.
    reg->set_expecting_progress(true);
    watchdog.pump(601.0);
    expect(reg->state() == StallState::Healthy, "resume re-bases the episode clock");
    watchdog.pump(604.0);
    expect(reg->state() == StallState::Healthy, "still inside the fresh threshold");
    watchdog.pump(607.0);
    expect(reg->state() == StallState::Suspected, "silence after resume suspects normally");

    // Pause again mid-episode: the ladder drops back to healthy without cancelling.
    reg->set_expecting_progress(false);
    watchdog.pump(608.0);
    expect(reg->state() == StallState::Healthy, "pausing clears the episode");
    expect(recorder.calls.load() == 0, "still no cancel");
}

struct FinishedFlag {
    std::atomic<bool> done{false};
};

bool flag_finished(void* context) noexcept {
    return static_cast<FinishedFlag*>(context)->done.load(std::memory_order_acquire);
}

void finished_predicate_ends_episode() {
    note_case("watchdog: a finished predicate ends the episode and stalls nothing further");
    runtime::ManualClock clock;
    ProgressWatchdog watchdog(clock);
    FinishedFlag flag;

    auto reg = watchdog.register_progress(ProgressRegistrationConfig{
        .name = "model-load",
        .stall_threshold_seconds = 5.0,
        .grace_seconds = 5.0,
        .stop_grace_seconds = 10.0,
        .finished = &flag_finished,
        .finished_context = &flag,
    });
    expect(reg.has_value(), "the registration registers");
    if (!reg) {
        return;
    }
    watchdog.pump(0.0);
    watchdog.pump(6.0);
    expect(reg->state() == StallState::Suspected, "suspected while unfinished");

    flag.done.store(true, std::memory_order_release);
    watchdog.pump(7.0);
    expect(reg->state() == StallState::Healthy, "finished clears the episode");
    watchdog.pump(100.0);
    expect(reg->state() == StallState::Healthy, "finished work never stalls again");
    expect(watchdog.cancels_issued() == 0, "no cancel for finished work");
}

void invalid_and_capacity_refusals() {
    note_case("watchdog: empty name / zero threshold refuse; a full table refuses, never grows");
    runtime::ManualClock clock;
    ProgressWatchdog watchdog(clock, ProgressWatchdogConfig{.capacity = 2});

    auto empty_name = watchdog.register_progress(ProgressRegistrationConfig{.name = ""});
    expect(!empty_name.has_value() &&
               empty_name.error() == appfw::WatchdogRegistrationError::InvalidRegistration,
           "an empty name refuses as invalid");
    auto zero_threshold = watchdog.register_progress(
        ProgressRegistrationConfig{.name = "x", .stall_threshold_seconds = 0.0});
    expect(!zero_threshold.has_value() &&
               zero_threshold.error() == appfw::WatchdogRegistrationError::InvalidRegistration,
           "a zero threshold refuses as invalid");
    expect(watchdog.refused() == 2, "both refusals counted");

    auto a = watchdog.register_progress(ProgressRegistrationConfig{.name = "a"});
    auto b = watchdog.register_progress(ProgressRegistrationConfig{.name = "b"});
    expect(a.has_value() && b.has_value(), "two registrations fill the table");
    auto third = watchdog.register_progress(ProgressRegistrationConfig{.name = "c"});
    expect(!third.has_value() &&
               third.error() == appfw::WatchdogRegistrationError::CapacityExceeded,
           "the third refuses at capacity without growing");
    a->unregister();
    auto c = watchdog.register_progress(ProgressRegistrationConfig{.name = "c"});
    expect(c.has_value(), "a freed slot registers again");
    expect(!a->active(), "an unregistered handle reads inactive");
}

void concurrent_note_progress_stays_exact() {
    note_case("watchdog: concurrent note_progress is exact (atomics only, bounded stress)");
    runtime::ManualClock clock;
    ProgressWatchdog watchdog(clock);
    auto reg = watchdog.register_progress(ProgressRegistrationConfig{.name = "hot-loop"});
    expect(reg.has_value(), "the registration registers");
    if (!reg) {
        return;
    }
    constexpr int kThreads = 4;
    constexpr int kNotes = 25000;
    std::vector<std::thread> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([&reg] {
            for (int i = 0; i < kNotes; ++i) {
                reg->note_progress(1);
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    expect(reg->progress_sequence() == static_cast<std::uint64_t>(kThreads * kNotes),
           "every concurrent note landed exactly once");
    expect(reg->units_total() == static_cast<std::uint64_t>(kThreads * kNotes),
           "every unit landed exactly once");
    watchdog.pump(0.0);
    expect(reg->state() == StallState::Healthy, "the hot loop reads healthy");
}

void polling_posts_tick_to_queue() {
    note_case("watchdog: the polling timer posts ticks; the ladder runs on the queue drain");
    runtime::ManualClock clock;
    runtime::TimerQueue timers;
    runtime::CompletionQueue queue;
    ProgressWatchdog watchdog(clock, ProgressWatchdogConfig{.poll_period_seconds = 2.0});
    CancelRecorder recorder;

    auto reg = watchdog.register_progress(ProgressRegistrationConfig{
        .name = "polled",
        .stall_threshold_seconds = 5.0,
        .grace_seconds = 5.0,
        .cancel_action = &count_cancel,
        .cancel_context = &recorder,
    });
    expect(reg.has_value(), "the registration registers");
    if (!reg) {
        return;
    }
    expect(watchdog.start_polling(timers, queue), "polling arms");

    // First tick (the registration was just made; the detector of progress samples nothing yet,
    // so this is the honest healthy baseline the ladder measures silence from).
    clock.advance(2.0);
    (void)timers.fire_due(clock.now_seconds());
    (void)queue.run(64);
    expect(reg->state() == StallState::Healthy, "the first tick establishes the baseline");

    // Fire due at t=10 without draining: the ladder has not run (timer thread only posts).
    clock.advance(8.0);
    (void)timers.fire_due(clock.now_seconds());
    expect(reg->state() == StallState::Healthy, "the timer fire alone ran no ladder");
    expect(queue.size() >= 1, "one tick posted");

    (void)queue.run(64);
    expect(reg->state() == StallState::Suspected, "the drain ran the ladder to Suspected");

    watchdog.stop_polling();
    expect(!watchdog.polling(), "polling stops");
    // The drain after stop runs any already-posted tick once (the Suspected above), then silence:
    // with the timer cancelled, later fires post nothing and the ladder cannot advance.
    (void)queue.run(64);
    clock.advance(10.0);
    (void)timers.fire_due(clock.now_seconds());
    (void)queue.run(64);
    expect(recorder.calls.load() == 0, "no ladder advance after stop_polling");
    expect(reg->state() == StallState::Suspected, "the episode froze at stop_polling");
}

void stall_emits_one_diagnostic_per_transition() {
    note_case("watchdog: transitions emit one diagnostic each (names/ages only, no payload)");
    runtime::ManualClock clock;
    diag::Logger logger;
    diag::MemoryLogSink sink(16);
    logger.add_sink(sink);
    diag::MetricsRegistry metrics;
    ProgressWatchdog watchdog(clock, {}, &logger, &metrics);
    CancelRecorder recorder;

    auto reg = watchdog.register_progress(ProgressRegistrationConfig{
        .name = "diag-stage",
        .stall_threshold_seconds = 2.0,
        .grace_seconds = 2.0,
        .stop_grace_seconds = 2.0,
        .cancel_action = &count_cancel,
        .cancel_context = &recorder,
    });
    expect(reg.has_value(), "the registration registers");
    if (!reg) {
        return;
    }
    watchdog.pump(0.0);
    watchdog.pump(3.0);
    watchdog.pump(6.0);
    watchdog.pump(9.0);
    expect(reg->state() == StallState::Abandoned, "the ladder reached Abandoned");
    expect(sink.records().size() == 3, "one record per transition (suspect/cancel/abandon)");
    expect(watchdog.diagnostics_emitted() == 3, "all three counted as emitted");
    if (!sink.records().empty()) {
        const std::string& first = sink.records().front().message;
        expect(first.find("TESSERA_HEAVY_STALL") != std::string::npos, "the stable code rides");
        expect(first.find("diag-stage") != std::string::npos, "the registration name rides");
        expect(first.find("suspected") != std::string::npos, "the state rides");
        expect(sink.records().front().category == diag::LogCategory::Memory,
               "in the memory category");
    }
    std::uint64_t abandoned_counted = 0;
    for (const auto& sample : metrics.snapshot()) {
        if (sample.name == "heavy.watchdog.abandoned") {
            abandoned_counted = sample.value;
        }
    }
    expect(abandoned_counted == 1, "the abandoned metric counted the quarantine");
}

struct StuckBodyState {
    std::mutex mutex;
    std::condition_variable released;
    bool go = false;
    void wait_release() {
        std::unique_lock lock(mutex);
        released.wait(lock, [this] { return go; });
    }
    void release() {
        {
            const std::lock_guard lock(mutex);
            go = true;
        }
        released.notify_all();
    }
};

void stuck_thread_body(void* raw, appfw::detail::StopToken&) {
    static_cast<StuckBodyState*>(raw)->wait_release();
}

struct StuckThreadHandle {
    appfw::ServiceThread* thread = nullptr;
};

void stop_stuck_thread(void* context) noexcept {
    static_cast<StuckThreadHandle*>(context)->thread->request_stop();
}

runtime::Task<void> join_driver(runtime::TaskContext, appfw::ServiceThread& thread,
                                appfw::StopContext stop_ctx, appfw::JoinOutcome& outcome) {
    outcome = co_await thread.join(stop_ctx);
    co_return;
}

void stuck_service_thread_quarantines_and_keeps_slot() {
    note_case("watchdog: a stuck ServiceThread body -> Abandoned; scope slot stays accounted");
    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    runtime::TimerQueue timers;
    appfw::TaskScope scope(clock, queue, appfw::TaskScopeConfig{.capacity = 4});
    ProgressWatchdog watchdog(clock);

    StuckBodyState state;
    auto started =
        appfw::ServiceThread::start(scope, appfw::ThreadConfig{}, &stuck_thread_body, &state);
    expect(started.has_value(), "the stuck body starts");
    if (!started) {
        return;
    }
    appfw::ServiceThread thread = std::move(*started);
    StuckThreadHandle handle{&thread};

    auto reg = watchdog.register_progress(ProgressRegistrationConfig{
        .name = "stuck-thread",
        .stall_threshold_seconds = 2.0,
        .grace_seconds = 2.0,
        .stop_grace_seconds = 3.0,
        .cancel_action = &stop_stuck_thread,
        .cancel_context = &handle,
    });
    expect(reg.has_value(), "the stuck thread registers");
    if (!reg) {
        state.release();
        return;
    }

    // The join (bounded by the stop context's clock/timers) resolves Abandoned at its deadline
    // while the watchdog ladder runs its own course; the scope slot stays counted throughout.
    appfw::StopContext stop;
    stop.task =
        runtime::TaskContext{&queue, runtime::CompletionPriority::Visible, {}, &clock, &timers};
    stop.deadline_seconds = 5.0;
    appfw::JoinOutcome outcome = appfw::JoinOutcome::Joined;
    runtime::Task<void> driver = join_driver(stop.task, thread, stop, outcome);
    expect(driver.start(), "the join driver starts");

    watchdog.pump(0.0);
    watchdog.pump(3.0);
    expect(reg->state() == StallState::Suspected, "the stuck body suspects");
    watchdog.pump(6.0);
    expect(reg->state() == StallState::Cancelling, "the watchdog requested stop cooperatively");
    (void)timers.fire_due(clock.now_seconds());
    (void)queue.run(64);

    clock.advance(10.0);
    (void)timers.fire_due(clock.now_seconds());
    watchdog.pump(10.0);
    (void)queue.run(64);
    expect(reg->state() == StallState::Abandoned, "the stuck body abandons at the watchdog");
    expect(outcome == appfw::JoinOutcome::Abandoned, "the join resolved Abandoned at the deadline");
    expect(!thread.finished(), "the thread itself is still running (never force-killed)");
    expect(scope.live() == 1, "the scope slot stays accounted while the body is stuck");
    expect(!scope.drained(), "the scope honestly reports not drained");

    // Releasing the body retires the slot; destroying handles afterwards is safe.
    state.release();
    for (int spin = 0; spin < 200000 && scope.live() != 0; ++spin) {
        (void)queue.run(64);
    }
    expect(scope.live() == 0, "the slot retires once the body finally exits");
    expect(thread.finished(), "finished() now polls true");
    reg->unregister();
    expect(!reg->active(), "the registration unregisters cleanly after the episode");
}

} // namespace

void run_progress_watchdog_cases() {
    suspected_then_cancel_after_grace();
    progress_during_grace_clears_episode();
    abandoned_after_stop_grace_stays_accounted();
    idle_paused_never_stalls();
    finished_predicate_ends_episode();
    invalid_and_capacity_refusals();
    concurrent_note_progress_stays_exact();
    polling_posts_tick_to_queue();
    stall_emits_one_diagnostic_per_transition();
    stuck_service_thread_quarantines_and_keeps_slot();
}

} // namespace heavy_memory_test
