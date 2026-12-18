// SPDX-License-Identifier: MIT
//
// `ServiceThread` implementation (compute-dataflow section 4.2, ADR-102 decision 2; slice S1).
// See the header for the contract; this file carries the thread frame, the detached reaper,
// the scope-accounting driver and the deadline-bounded `join` coroutine.
//
// Two wake paths suspend a coroutine on the thread's exit, and both use the same shape: a
// one-shot helper thread waits on the core's condition variable and posts the suspended
// task's resume (which the runtime coalesces, so a double post is harmless). A helper per
// suspended wait is start/stop work, never frame work, and it keeps the core free of any
// queue pointer - the core must be usable after its owner (and the queue) are gone.

#include "tessera/appfw/service_thread.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <cmath>
#include <coroutine>
#include <exception>
#include <optional>
#include <stdexcept>
#include <utility>

namespace tessera::appfw {

namespace {

// The thread's outer frame (section 4.2 rule 3): converts every escape into a `ThreadFault`
// value and always marks the core finished, so a faulted body is indistinguishable in shape
// from a clean exit to everyone waiting on it. Integer throws keep their value in
// `native_code`; everything else is bucketed by kind with code 0.
void run_body_guarded(detail::ServiceThreadCore& core, ServiceThread::Body body,
                      void* ctx) noexcept {
    ThreadFault fault{};
    try {
        body(ctx, core.token);
    } catch (const std::exception&) {
        fault.kind = FaultKind::StandardException;
    } catch (const std::int64_t code) {
        fault.kind = FaultKind::ForeignValue;
        fault.native_code = code;
    } catch (const std::uint64_t code) {
        fault.kind = FaultKind::ForeignValue;
        fault.native_code = static_cast<std::int64_t>(code);
    } catch (const int code) {
        fault.kind = FaultKind::ForeignValue;
        fault.native_code = static_cast<std::int64_t>(code);
    } catch (...) {
        fault.kind = FaultKind::Unknown;
    }
    core.record_fault(fault);
    core.mark_finished_and_notify();
}

// The detached reaper: owns the `std::thread` object of an abandoned core and joins it when
// the body exits. It is the only detached thread this file creates besides the wake helpers,
// and it detaches nothing it does not own - the core's reference count is what keeps the
// thread object (and thus the join) alive until the reaper releases it.
void reaper_main(std::shared_ptr<detail::ServiceThreadCore> core) noexcept {
    if (core->thread.joinable()) {
        core->thread.join();
    }
}

void launch_reaper(const std::shared_ptr<detail::ServiceThreadCore>& core) {
    std::thread([held = core] { reaper_main(held); }).detach();
}

// The scope-accounting driver (started by `ServiceThread::start`): waits for the thread to
// finish, then releases the reserved scope slot from a completion-queue resume. Its context
// is the owner's driver context (token-free, like `TaskScope`'s own drivers), so a scope
// close cannot skip the retirement. The driver is started directly, not through `spawn`,
// because `spawn` would reserve a *second* slot on top of the one `start` already reserved.
//
// The wait itself suspends on a helper thread per the file header's shape: the helper waits
// on the core's condition variable and posts this task's resume.
class AccountingAwaiter {
public:
    // Weak, not strong: the coroutine frame is owned by `core->accounting_driver`, so a frame
    // holding a strong reference to its own core is a reference cycle that leaks the thread core
    // and the scope state after every ServiceThread start (issue #1891). `core` stays alive
    // while the driver runs because it owns the driver task; if it has already been reaped, the
    // thread is finished and the slot can retire immediately.
    explicit AccountingAwaiter(std::weak_ptr<detail::ServiceThreadCore> core)
        : core_(std::move(core)) {}

    [[nodiscard]] bool await_ready() const noexcept {
        const std::shared_ptr<detail::ServiceThreadCore> core = core_.lock();
        return core == nullptr || core->finished();
    }

    template<typename Promise> bool await_suspend(std::coroutine_handle<Promise> parent) {
        std::shared_ptr<detail::ServiceThreadCore> core = core_.lock();
        if (core == nullptr) {
            return false;
        }
        std::shared_ptr<runtime::detail::TaskStateBase> state = parent.promise().self_.lock();
        if (state == nullptr) {
            throw std::logic_error("awaited outside a Tessera task coroutine");
        }
        state->arm_cancel_wakeup();
        std::thread([core = std::move(core), held = state] {
            std::unique_lock<std::mutex> lock(core->mutex_);
            core->notify_.wait(lock, [&core] { return core->finished(); });
            lock.unlock();
            held->post_resume();
        }).detach();
        return true;
    }

    void await_resume() const noexcept {}

private:
    std::weak_ptr<detail::ServiceThreadCore> core_;
};

runtime::Task<void> drive_accounting(runtime::TaskContext,
                                     std::weak_ptr<detail::ServiceThreadCore> core,
                                     std::shared_ptr<detail::TaskScopeState> scope,
                                     std::size_t index, std::uint32_t generation) {
    co_await AccountingAwaiter{std::move(core)};
    scope->release_accounted(index, generation);
    co_return;
}

// The gate behind one `join` await: whichever of {thread finished, deadline elapsed} claims
// it first posts the single resume; the loser becomes a no-op. Timer callbacks and the
// finish helper both claim under the mutex and post outside it, so the suspended frame is
// never resumed while the gate lock is held.
struct JoinGate {
    std::mutex mutex;
    runtime::detail::TaskStateBase* parent = nullptr;
    bool claimed = false;
    bool thread_finished = false;
    std::optional<runtime::TimerId> timer;
    runtime::TimerQueue* timers = nullptr;

    bool claim(bool finished_first) noexcept {
        runtime::detail::TaskStateBase* to_post = nullptr;
        {
            const std::lock_guard<std::mutex> lock(mutex);
            if (claimed) {
                return false;
            }
            claimed = true;
            thread_finished = finished_first;
            to_post = parent;
            parent = nullptr;
        }
        if (to_post != nullptr) {
            to_post->post_resume();
        }
        return true;
    }

    void disarm_timer() noexcept {
        std::optional<runtime::TimerId> stale;
        {
            const std::lock_guard<std::mutex> lock(mutex);
            stale = timer;
            timer.reset();
        }
        if (timers != nullptr && stale.has_value()) {
            timers->cancel(*stale);
        }
    }

    ~JoinGate() {
        disarm_timer();
    }
};

// The awaiter `join` suspends on (the `DelayAwaiter` shape from `task_time.hpp`): capture
// the parent state, arm its eager-cancellation hook, register the finish wake and the
// deadline timer; whichever claims the gate first posts the single resume, and the resumed
// body disarms the timer. Without clock/timer seams in the stop context the join is
// unbounded - the header states this loudly, because a stop that can hang forever is a
// contract bug the caller should see in review, not at teardown.
class JoinAwaiter {
public:
    JoinAwaiter(std::shared_ptr<detail::ServiceThreadCore> core, StopContext stop_ctx)
        : core_(std::move(core)),
          gate_(std::make_shared<JoinGate>()),
          stop_ctx_(stop_ctx) {}

    [[nodiscard]] bool await_ready() const noexcept {
        return core_->finished();
    }

    template<typename Promise> bool await_suspend(std::coroutine_handle<Promise> parent) {
        std::shared_ptr<runtime::detail::TaskStateBase> state = parent.promise().self_.lock();
        if (state == nullptr) {
            throw std::logic_error("join awaited outside a Tessera task coroutine");
        }
        state->arm_cancel_wakeup();
        gate_->parent = state.get();
        gate_->timers = stop_ctx_.task.timers;

        // The finish wake: one helper thread per join, posting the resume when the core
        // reports finished.
        std::thread([core = core_, gate = gate_] {
            std::unique_lock<std::mutex> lock(core->mutex_);
            core->notify_.wait(lock, [core] { return core->finished(); });
            lock.unlock();
            (void)gate->claim(true);
        }).detach();

        // The deadline, on the stop context's clock/timer seams when present.
        if (stop_ctx_.task.clock != nullptr && stop_ctx_.task.timers != nullptr &&
            std::isfinite(stop_ctx_.deadline_seconds)) {
            const double now = stop_ctx_.task.clock->now_seconds();
            if (!(now < stop_ctx_.deadline_seconds)) {
                (void)gate_->claim(false);
            } else {
                const std::weak_ptr<JoinGate> weak_gate = gate_;
                const std::optional<runtime::TimerId> id = stop_ctx_.task.timers->schedule_one_shot(
                    stop_ctx_.deadline_seconds, [weak_gate] {
                        if (const std::shared_ptr<JoinGate> locked = weak_gate.lock()) {
                            (void)locked->claim(false);
                        }
                    });
                if (!id) {
                    throw std::runtime_error("timer queue rejected the join deadline");
                }
                gate_->timer = *id;
            }
        }

        // The thread may have finished while the timer was being armed.
        if (core_->finished()) {
            (void)gate_->claim(true);
        }
        return true;
    }

    JoinOutcome await_resume() {
        gate_->disarm_timer();
        // Two ways to arrive here unclaimed: `await_ready()` was true (the body had already
        // finished before the suspension, so no gate claim ever ran), or the gate lost its
        // race by being claimed after this resume was already posted (absorbed above). In
        // both, the core's finished flag is the truth: a finished body is Joined, anything
        // else is the deadline (or an absorbed late claim) and reports Abandoned.
        const bool finished = gate_->thread_finished || core_->finished();
        return finished ? JoinOutcome::Joined : JoinOutcome::Abandoned;
    }

private:
    std::shared_ptr<detail::ServiceThreadCore> core_;
    std::shared_ptr<JoinGate> gate_;
    StopContext stop_ctx_;
};

// The join coroutine proper: requests stop first (section 4.2 rule 2), awaits, and on a
// clean finish reaps the thread object. The free-body shape (context first) is what
// `runtime::Task`'s promise consumes; `service` rides as a trailing parameter.
runtime::Task<JoinOutcome> run_join(runtime::TaskContext,
                                    std::shared_ptr<detail::ServiceThreadCore> core,
                                    StopContext stop_ctx) {
    if (core == nullptr) {
        co_return JoinOutcome::Joined;
    }
    core->token.request_stop();
    const JoinOutcome outcome = co_await JoinAwaiter{core, stop_ctx};
    if (outcome == JoinOutcome::Joined && core->thread.joinable()) {
        core->thread.join();
    }
    co_return outcome;
}

} // namespace

ServiceThread::~ServiceThread() {
    reset();
}

void ServiceThread::reset() noexcept {
    if (core_ == nullptr) {
        return;
    }
    core_->token.request_stop();
    if (core_->finished()) {
        // Already exited: reap here. The body is done, so this join waits on nothing but
        // thread teardown, never on the body - and it happens on whatever thread destroys
        // the handle, which the contract keeps off the frame path.
        if (core_->thread.joinable()) {
            core_->thread.join();
        }
    } else {
        // Still running: the detached reaper owns the join from here (the header's Abandoned
        // rule). The core's reference count keeps the thread object alive until it exits.
        try {
            launch_reaper(core_);
        } catch (...) {
            // Reaper creation failed (resource exhaustion at teardown): the thread object
            // lives in the core, which outlives the handle, so the join is deferred rather
            // than lost. Nothing here may throw out of a destructor.
        }
    }
    core_.reset();
}

std::expected<ServiceThread, ServiceError> ServiceThread::start(TaskScope& owner, ThreadConfig cfg,
                                                                Body body, void* ctx) {
    (void)cfg; // the name is a diagnostic: OS thread naming is a later slice
    if (body == nullptr) {
        return std::unexpected(ServiceError{ServiceErrorCode::InvalidState, {}, {}});
    }
    std::size_t index = 0;
    std::uint32_t generation = 0;
    if (!owner.reserve_accounted_child(index, generation)) {
        return std::unexpected(ServiceError{ServiceErrorCode::CapacityExceeded, {}, {}});
    }

    auto core = std::make_shared<detail::ServiceThreadCore>();
    core->thread = std::thread([held = core, body, ctx] { run_body_guarded(*held, body, ctx); });

    // The accounting driver: started on the owner's token-free driver context so the slot
    // retires even when the scope is closing. It holds the scope state strongly for exactly
    // the thread's life, which is what makes the release-after-scope-death case a no-op on a
    // live-but-unowned state rather than a dangling write.
    auto scope_state = owner.state_for_accounting();
    core->accounting_driver = drive_accounting(owner.driver_context_for_accounting(), core,
                                               scope_state, index, generation);
    if (!core->accounting_driver.start()) {
        // The queue refused the first resume: nothing will retire the slot, so release it now
        // and stop the thread we just started rather than leaking it unaccounted.
        core->token.request_stop();
        core->thread.join();
        owner.release_accounted_child(index, generation);
        return std::unexpected(ServiceError{ServiceErrorCode::CapacityExceeded, {}, {}});
    }

    return ServiceThread(std::move(core));
}

runtime::Task<JoinOutcome> ServiceThread::join(StopContext& stop_ctx) {
    auto core = core_;
    if (core == nullptr) {
        // An empty handle joins trivially. The coroutine still needs a context to be created
        // with; the stop context supplies it.
        auto empty = [](runtime::TaskContext) -> runtime::Task<JoinOutcome> {
            co_return JoinOutcome::Joined;
        };
        co_return co_await empty(stop_ctx.task);
    }
    co_return co_await run_join(stop_ctx.task, std::move(core), stop_ctx);
}

} // namespace tessera::appfw
