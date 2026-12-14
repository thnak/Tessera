// SPDX-License-Identifier: MIT
//
// `ProgressWatchdog` quarantine case (split from progress_watchdog_tests.cpp on
// 2026-12-14 to respect the 500-line file limit): a stuck ServiceThread body reaches
// Abandoned, keeps its TaskScope slot accounted, and retires cleanly once released.

#include "heavy_memory_test_support.hpp"
#include "tessera/appfw/progress_watchdog.hpp"
#include "tessera/appfw/service_thread.hpp"
#include "tessera/appfw/task_scope.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <condition_variable>
#include <mutex>

namespace heavy_memory_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;

namespace {

using appfw::ProgressRegistrationConfig;
using appfw::ProgressWatchdog;
using appfw::StallState;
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

void run_progress_watchdog_stuck_cases() {
    stuck_service_thread_quarantines_and_keeps_slot();
}

} // namespace heavy_memory_test
