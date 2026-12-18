// SPDX-License-Identifier: MIT
//
// `ServiceThread` (compute-dataflow section 4.2): start/stop/join on the completion queue,
// the stop deadline with a stuck thread (Abandoned, no hang, no use-after-free), body faults
// as values, idempotent stop, scope-budget accounting, and destructor-with-live-thread safety.
//
// Synchronization is by atomics and condition variables only: bodies signal through atomics,
// the test waits by pumping the completion queue (the only deterministic "wait" a coroutine
// has), and the stuck-thread case uses a condition variable the test itself releases at the
// end. No sleeps anywhere.

#include "compute_primitives_test_support.hpp"
#include "tessera/appfw/service.hpp"
#include "tessera/appfw/service_thread.hpp"
#include "tessera/appfw/task_scope.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace compute_test {

namespace {

// Spin budget for waiting on a service thread to finish. Generous on purpose: the thread may not be
// scheduled for a long while on a loaded machine or under AddressSanitizer, and a tight budget
// flakes the assertion that follows rather than the wait.
constexpr int kFinishSpins = 20000000;

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
using appfw::FaultKind;
using appfw::JoinOutcome;
using appfw::ServiceThread;
using appfw::ThreadConfig;

// A body that polls stop and counts its iterations, so the test can prove it ran and exited
// through the token.
struct PollBodyState {
    std::atomic<int> iterations{0};
    std::atomic<bool> saw_stop{false};
};

void poll_body(void* raw, appfw::detail::StopToken& stop) {
    auto* state = static_cast<PollBodyState*>(raw);
    while (!stop.stop_requested()) {
        state->iterations.fetch_add(1, std::memory_order_relaxed);
    }
    state->saw_stop.store(true, std::memory_order_seq_cst);
}

struct ThrowBodyState {
    int mode = 0; // 1 = std::exception, 2 = int throw, 3 = clean
};

void throwing_body(void* raw, appfw::detail::StopToken&) {
    auto* state = static_cast<ThrowBodyState*>(raw);
    if (state->mode == 1) {
        throw std::runtime_error("body exploded");
    }
    if (state->mode == 2) {
        throw 12345;
    }
}

// A body that ignores stop forever (until the test releases it): the Abandoned case.
struct StuckBodyState {
    std::mutex mutex;
    std::condition_variable released;
    bool go = false;
    void wait_release() {
        std::unique_lock<std::mutex> lock(mutex);
        released.wait(lock, [this] { return go; });
    }
    void release() {
        {
            const std::lock_guard<std::mutex> lock(mutex);
            go = true;
        }
        released.notify_all();
    }
};

void stuck_body(void* raw, appfw::detail::StopToken&) {
    static_cast<StuckBodyState*>(raw)->wait_release();
}

// The coroutine the test awaits `join` through, per the TaskScope driver shape: context
// first, outcome out through a reference the test reads after the drain.
runtime::Task<void> join_driver(runtime::TaskContext, ServiceThread& thread,
                                appfw::StopContext stop_ctx, JoinOutcome& outcome) {
    outcome = co_await thread.join(stop_ctx);
    co_return;
}

// Builds a stop context with the queue, clock and timer seams the deadline path needs. The
// deadline is absolute on `clock`; the caller advances the ManualClock and fires the queue.
appfw::StopContext make_stop(runtime::CompletionQueue& queue, runtime::Clock& clock,
                             runtime::TimerQueue& timers, double deadline_seconds) {
    appfw::StopContext stop;
    stop.task =
        runtime::TaskContext{&queue, runtime::CompletionPriority::Visible, {}, &clock, &timers};
    stop.deadline_seconds = deadline_seconds;
    return stop;
}

bool start_stop_join_happy_path() {
    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    appfw::TaskScope scope(clock, queue, appfw::TaskScopeConfig{.capacity = 4});

    PollBodyState state;
    auto started = ServiceThread::start(scope, ThreadConfig{}, &poll_body, &state);
    bool ok = true;
    ok = expect(started.has_value(), "start succeeds in a live scope with budget");
    if (!started) {
        return false;
    }
    ServiceThread thread = std::move(*started);
    ok = expect(thread.valid(), "started handle is valid") && ok;
    ok = expect(scope.live() == 1, "the thread occupies one scope child slot") && ok;

    // Wait until the body is demonstrably running (bounded spins on the atomic, no sleep).
    // The bound is generous on purpose: under a loaded parallel build the worker may not be
    // scheduled for a long while, and a tight spin budget flakes the assertion below rather
    // than proving anything about the thread.
    for (int spin = 0; spin < 20000000 && state.iterations.load() == 0; ++spin) {
    }
    ok = expect(state.iterations.load() > 0, "the body ran and polled") && ok;

    runtime::TimerQueue timers;
    JoinOutcome outcome = JoinOutcome::Abandoned;
    appfw::StopContext stop = make_stop(queue, clock, timers, 60.0);
    runtime::Task<void> driver = join_driver(stop.task, thread, stop, outcome);
    ok = expect(driver.start(), "the join driver starts on the queue") && ok;
    // The finish wake posts asynchronously (a helper thread waits on the core), so drain
    // until the join has resolved rather than assuming one drain catches the post.
    (void)pump_until(queue, [&] { return driver.done(); });
    ok = expect(outcome == JoinOutcome::Joined, "join resolves Joined once the body exits") && ok;
    ok = expect(state.saw_stop.load(), "the body exited through stop_requested()") && ok;
    ok = expect(thread.finished(), "finished() polls true after the join") && ok;
    ok = expect(thread.fault().clean(), "a clean exit records no fault") && ok;
    (void)pump_until(queue, [&] { return scope.live() == 0; });
    ok = expect(scope.live() == 0, "the scope slot retired when the thread finished") && ok;
    ok = expect(scope.drained(), "the scope drains") && ok;
    return ok;
}

bool stuck_thread_abandons_at_the_deadline_and_scope_stays_honest() {
    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    appfw::TaskScope scope(clock, queue, appfw::TaskScopeConfig{.capacity = 4});

    StuckBodyState state;
    auto started = ServiceThread::start(scope, ThreadConfig{}, &stuck_body, &state);
    bool ok = true;
    ok = expect(started.has_value(), "stuck body starts");
    if (!started) {
        return false;
    }
    ServiceThread thread = std::move(*started);

    runtime::TimerQueue timers;
    JoinOutcome outcome = JoinOutcome::Joined;
    appfw::StopContext stop = make_stop(queue, clock, timers, 5.0);
    runtime::Task<void> driver = join_driver(stop.task, thread, stop, outcome);
    ok = expect(driver.start(), "join driver starts") && ok;
    (void)pump(queue);
    ok = expect(!driver.done(), "the join is still pending before the deadline") && ok;

    // Advance past the deadline and fire the timer queue: the join must resolve Abandoned
    // without joining the stuck thread and without hanging the drain.
    clock.advance(10.0);
    (void)timers.fire_due(clock.now_seconds());
    (void)pump(queue);
    ok = expect(driver.done(), "the join resolved at the deadline") && ok;
    ok = expect(outcome == JoinOutcome::Abandoned, "a stuck thread marks the join Abandoned") && ok;
    ok = expect(!thread.finished(), "the thread itself is still running") && ok;
    ok = expect(scope.live() == 1,
                "the scope still counts the live thread: tick() will not claim Closed") &&
         ok;
    ok = expect(!scope.drained(), "the scope honestly reports not drained") && ok;

    // Release the stuck body: the accounting driver must retire the slot and the handle's
    // destructor path stays safe.
    state.release();
    (void)pump_until(queue, [&] { return scope.live() == 0; });
    ok =
        expect(scope.live() == 0, "the slot retires once the abandoned thread finally exits") && ok;
    ok = expect(thread.finished(), "finished() now polls true") && ok;
    return ok;
}

bool body_faults_are_values() {
    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    appfw::TaskScope scope(clock, queue, appfw::TaskScopeConfig{.capacity = 8});

    bool ok = true;
    {
        ThrowBodyState state{.mode = 1};
        auto started = ServiceThread::start(scope, ThreadConfig{}, &throwing_body, &state);
        ok = expect(started.has_value(), "throwing (std) body starts") && ok;
        ServiceThread thread = std::move(*started);
        for (int spin = 0; spin < kFinishSpins && !thread.finished(); ++spin) {
        }
        ok = expect(thread.finished(), "a faulted body still finishes") && ok;
        ok = expect(thread.fault().kind == FaultKind::StandardException,
                    "a std::exception throw records StandardException") &&
             ok;
    }
    {
        ThrowBodyState state{.mode = 2};
        auto started = ServiceThread::start(scope, ThreadConfig{}, &throwing_body, &state);
        ok = expect(started.has_value(), "throwing (int) body starts") && ok;
        ServiceThread thread = std::move(*started);
        for (int spin = 0; spin < kFinishSpins && !thread.finished(); ++spin) {
        }
        ok = expect(thread.fault().kind == FaultKind::ForeignValue &&
                        thread.fault().native_code == 12345,
                    "an integer throw keeps its value as the native code") &&
             ok;
    }
    {
        ThrowBodyState state{.mode = 3};
        auto started = ServiceThread::start(scope, ThreadConfig{}, &throwing_body, &state);
        ok = expect(started.has_value(), "clean body starts") && ok;
        ServiceThread thread = std::move(*started);
        for (int spin = 0; spin < kFinishSpins && !thread.finished(); ++spin) {
        }
        ok = expect(thread.fault().clean(), "a clean body records no fault") && ok;
    }
    (void)pump_until(queue, [&] { return scope.drained(); });
    ok = expect(scope.drained(), "all three threads retired their scope slots") && ok;
    return ok;
}

bool request_stop_is_idempotent_and_empty_handles_are_safe() {
    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    appfw::TaskScope scope(clock, queue, appfw::TaskScopeConfig{.capacity = 4});

    PollBodyState state;
    auto started = ServiceThread::start(scope, ThreadConfig{}, &poll_body, &state);
    bool ok = true;
    ok = expect(started.has_value(), "start for the idempotence check");
    if (!started) {
        return false;
    }
    ServiceThread thread = std::move(*started);
    thread.request_stop();
    thread.request_stop();
    thread.request_stop();
    ok = expect(thread.stop_requested(), "stop flag is set after request_stop") && ok;
    for (int spin = 0; spin < kFinishSpins && !thread.finished(); ++spin) {
    }
    ok = expect(thread.finished(), "the body exited after the repeated stops") && ok;

    ServiceThread empty;
    empty.request_stop(); // no-op, must not crash
    ok = expect(!empty.valid() && empty.finished() && empty.fault().clean(),
                "an empty handle is inert") &&
         ok;
    (void)pump(queue);
    return ok;
}

bool scope_budget_is_enforced() {
    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    appfw::TaskScope scope(clock, queue, appfw::TaskScopeConfig{.capacity = 1});

    PollBodyState first;
    PollBodyState second;
    auto one = ServiceThread::start(scope, ThreadConfig{}, &poll_body, &first);
    bool ok = true;
    ok = expect(one.has_value(), "the single budget slot starts one thread");
    auto two = ServiceThread::start(scope, ThreadConfig{}, &poll_body, &second);
    ok = expect(!two.has_value() && two.error().code == appfw::ServiceErrorCode::CapacityExceeded,
                "a second thread past the budget is refused") &&
         ok;
    ok = expect(scope.live() == 1, "only the first thread is accounted") && ok;
    if (one) {
        (*one).request_stop();
        for (int spin = 0; spin < kFinishSpins && !(*one).finished(); ++spin) {
        }
    }
    (void)pump_until(queue, [&] { return scope.drained(); });
    ok = expect(scope.drained(), "the budget frees up after the thread exits") && ok;
    return ok;
}

bool cancelled_scope_refuses_new_threads() {
    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    appfw::TaskScope scope(clock, queue, appfw::TaskScopeConfig{.capacity = 4});
    scope.cancel();

    PollBodyState state;
    auto started = ServiceThread::start(scope, ThreadConfig{}, &poll_body, &state);
    bool ok = true;
    ok = expect(!started.has_value(), "a cancelled scope refuses to start a thread");
    ok = expect(scope.live() == 0, "nothing was started") && ok;
    return ok;
}

bool destructor_with_live_thread_is_safe_and_releases_scope() {
    runtime::ManualClock clock;
    runtime::CompletionQueue queue;
    std::weak_ptr<appfw::detail::TaskScopeState> scope_state;
    bool ok = true;
    {
        appfw::TaskScope scope(clock, queue, appfw::TaskScopeConfig{.capacity = 4});
        scope_state = scope.state_for_accounting();

        StuckBodyState state;
        {
            auto started = ServiceThread::start(scope, ThreadConfig{}, &stuck_body, &state);
            ok = expect(started.has_value(), "abandon-path thread starts") && ok;
            if (!started) {
                return false;
            }
            ServiceThread thread = std::move(*started);
            // The handle dies here while the body is stuck: the core and its detached reaper
            // keep the thread alive and joinable, and the scope slot stays accounted until the
            // body finally exits.
            ok = expect(scope.live() == 1, "slot accounted while the body runs") && ok;
        }
        ok = expect(scope.live() == 1, "the slot outlives the destroyed handle") && ok;
        state.release();
        (void)pump_until(queue, [&] { return scope.live() == 0; });
        ok = expect(scope.live() == 0, "the reaper-joined thread retires the slot on exit") && ok;
        ok = expect(scope.drained(), "scope drains after the abandoned thread exits") && ok;
    }
    // Regression (issue #1891): the accounting driver frame used to hold a strong reference to
    // the thread core that owns the driver, a cycle that leaked both after every start. The
    // slot retires inside the driver, while the detached finish-helper and reaper may still
    // hold the core for a moment; yield until they release it, bounded so a cycle still fails.
    for (int spin = 0; spin < kFinishSpins && !scope_state.expired(); ++spin) {
        std::this_thread::yield();
    }
    ok = expect(scope_state.expired(), "the finished thread and scope release all shared state") &&
         ok;
    return ok;
}

bool wake_registration_fires_on_request_stop() {
    // The token's wake contract, tested directly: the in-body registration path is the same
    // code reached through the core's token, and the stuck-thread cases above already prove
    // the condition-variable wake the helpers wait on.
    struct WakeState {
        std::atomic<int> wakes{0};
    };
    auto wake_fn = [](void* raw) {
        static_cast<WakeState*>(raw)->wakes.fetch_add(1, std::memory_order_relaxed);
    };

    appfw::detail::StopToken token;
    WakeState direct;
    bool ok = true;
    ok = expect(token.register_wake(wake_fn, &direct), "first wake registration succeeds");
    token.request_stop();
    ok = expect(direct.wakes.load() == 1, "request_stop invoked the registered wake once") && ok;
    token.request_stop();
    ok = expect(direct.wakes.load() == 2,
                "a second request_stop wakes again (idempotent flag, live wake)") &&
         ok;
    ok = expect(!token.register_wake(wake_fn, &direct) && direct.wakes.load() == 3,
                "registering after stop runs the wake immediately and reports false") &&
         ok;
    ok = expect(token.stop_requested(), "the token reports its stop state") && ok;
    return ok;
}

} // namespace

int run_service_thread_tests() {
    bool ok = start_stop_join_happy_path();
    ok = expect(stuck_thread_abandons_at_the_deadline_and_scope_stays_honest(),
                "stuck thread abandons at the deadline") &&
         ok;
    ok = expect(body_faults_are_values(), "body faults are values") && ok;
    ok = expect(request_stop_is_idempotent_and_empty_handles_are_safe(), "idempotent stop") && ok;
    ok = expect(scope_budget_is_enforced(), "scope budget enforced") && ok;
    ok = expect(cancelled_scope_refuses_new_threads(), "cancelled scope refuses") && ok;
    ok =
        expect(destructor_with_live_thread_is_safe_and_releases_scope(), "destructor safety") && ok;
    ok = expect(wake_registration_fires_on_request_stop(), "wake registration") && ok;
    return ok ? 0 : 1;
}

} // namespace compute_test
