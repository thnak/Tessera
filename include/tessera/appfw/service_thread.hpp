// SPDX-License-Identifier: MIT
//
// `ServiceThread`: a long-lived, cooperative-stop OS thread owned by a service's `TaskScope`
// (compute-dataflow section 4.2, ADR-102 decision 2; slice S1). A capture or compute loop is
// neither a coroutine on the completion queue nor a bounded job pool job: it blocks on its own
// wait object for the life of an open device and must stop on request. This primitive owns
// that thread's lifecycle so the rules of section 4.2 hold structurally:
//
//   * a thread is started only inside a live `TaskScope`, and counted against the scope's
//     existing bounded child budget (see the accounting note below) - no detached tasks;
//   * `request_stop()` is idempotent and wakes registered waits; `join()` is a coroutine
//     awaitable on the completion queue bounded by the stop deadline, so nothing ever joins
//     on the UI thread;
//   * a thread that misses its stop deadline is reported `Abandoned` (through the join
//     result), and its core stays alive by reference count until the thread actually exits,
//     so late writes land in a core that is being thrown away, never in freed memory - the
//     same trade-off `TaskScope` documents for a child that ignores its token;
//   * exceptions never leave the thread body: the outer frame catches everything and records
//     a `ThreadFault` value (kind + native code), retrievable after joining. S1 deliberately
//     does not post a DeviceEvent to the completion queue from here; the `ObservablePublisher`
//     route is how a service surfaces faults to the UI once it has its own error mapping.
//
// Accounting: `ServiceThread::start` spawns a token-free driver coroutine on the owner scope
// whose whole job is to await the completion-queue signalling loop below. The driver occupies
// one ordinary `TaskScope` child slot, so the scope's capacity, `live()`/`drained()` and
// deadline-bounded `close()` accounting all see the thread without a second budget. A closed,
// cancelled or full scope refuses the start. When the thread finishes, the signalling loop
// wakes the driver, the slot retires, and the scope drains truthfully. If the join deadline
// abandons the thread, the scope's driver keeps occupying its slot until the thread exits:
// `TaskScope::tick()` then reports `TimedOut`/`Closing` rather than a false `Closed`, which
// is exactly the visible-cost rule the scope header states for token-ignoring children.
//
// Abandoned ownership: the thread body runs on a heap `Core` shared between the owning
// `ServiceThread` handle, the thread itself, and any in-flight `join` awaiters. Destroying
// the handle while the thread is live requests stop and releases the handle's reference; the
// thread keeps the core (and its `std::thread` object, joined by a detached reaper) alive
// until it exits. Nothing is detached without an owner: the reaper is that owner, and the
// core's lifetime is the proof. The trade is stated plainly: a thread that ignores stop
// requests keeps its core, and with it any state the body captured by reference, alive until
// it exits - a body that captures its owner's members by reference must therefore treat the
// `StopToken` as the only lifetime guarantee it has (see the token's rules below).
//
// The thread body may touch: its own rings/mailboxes, the device SDK, the compute library, OS
// APIs, atomics, and `CompletionQueue::post` - and via `ObservablePublisher`, a mailbox. It
// must not touch the scene, services, observables, or the `rhi::Device` (section 4.2 rule 4).

#pragma once

#include "tessera/appfw/service.hpp"
#include "tessera/appfw/task_scope.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/task.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace tessera::appfw {

// Thread configuration. Deliberately minimal in S1: a name for diagnostics and the stack size
// forwarded to the OS. Anything richer (scheduling class, affinity) belongs to the slice that
// first needs it, on the same reasoning as `TaskScopeConfig`.
struct ThreadConfig {
    const char* name = nullptr;
    std::size_t stack_size = 0; // 0 = platform default
};

// What a finished thread body died of. `None` is a clean exit; the rest are the catch-all
// buckets of the thread's outer frame. `native_code` carries the platform error (a user
// library's error code lands there through the body's own mapping in later slices).
enum class FaultKind : std::uint8_t {
    None,
    // A `std::exception`-derived throw whose `what()` text is not retained by design: the
    // thread records no allocation after construction, so S1 keeps only the kind and code 0.
    StandardException,
    // `throw <integer-like>` or any other non-std throw. The value is preserved when the
    // thrown type is integral, so a device library's `throw (int)code` survives.
    ForeignValue,
    Unknown,
};

struct ThreadFault {
    FaultKind kind = FaultKind::None;
    std::int64_t native_code = 0;

    [[nodiscard]] constexpr bool operator==(const ThreadFault&) const noexcept = default;
    [[nodiscard]] bool clean() const noexcept {
        return kind == FaultKind::None;
    }
};

// How a `join` ended. `Joined` means the thread exited and was reaped; `Abandoned` means the
// stop deadline elapsed first (the thread is still running and the core keeps it alive - the
// caller reports the service `Abandoned`, exactly as the runner does for an overrunning stop).
enum class JoinOutcome : std::uint8_t {
    Joined,
    Abandoned,
};

namespace detail {

class ServiceThreadCore;

// The completion-queue signalling loops that suspend on the thread's exit (`JoinAwaiter` for
// `join`, `AccountingAwaiter` for the scope driver) are private to service_thread.cpp; both
// await this core's condition variable and post the suspended task's resume.

// The cooperative-stop view handed to the thread body. Patterns:
//   * poll: `stop_requested()` between units of work;
//   * wake: register a wake callback (called on any thread that requests stop, so callbacks
//     must only post/notify, never touch UI-owned state), or wait on a condition variable the
//     caller owns after checking `stop_requested()`.
// For S1 the wake registration is one slot: a body that needs to wake two independent waits
// owns the fan-out itself with an atomic counter. `stop_requested()` reads a relaxed atomic;
// the request-side stores are seq_cst so a body that observes the flag also observes every
// write the requester made before requesting stop (publishing the stop reason is the
// canonical use).
class StopToken {
public:
    using WakeFn = void (*)(void* context);

    StopToken() = default; // not used: bodies receive the core's token

    [[nodiscard]] bool stop_requested() const noexcept {
        return requested_.load(std::memory_order_seq_cst);
    }

    // Registers the single wake callback invoked by `request_stop`. Returns false when stop
    // was already requested (the callback is then invoked synchronously, so the caller still
    // gets its wake). The slot is mutex-guarded rather than an atomic struct: a 16-byte atomic
    // would need libatomic on this platform, and registration is start/stop work, not a frame
    // path, so a short lock is the honest cost.
    bool register_wake(WakeFn fn, void* context) noexcept {
        WakeRegistration registration{};
        {
            const std::lock_guard<std::mutex> lock(wake_mutex_);
            if (requested_.load(std::memory_order_seq_cst)) {
                if (fn != nullptr) {
                    fn(context);
                }
                return false;
            }
            wake_ = WakeRegistration{fn, context};
            registration = wake_;
        }
        (void)registration;
        return true;
    }

    // Idempotent. Called by the owner (UI thread) or by the scope's cancellation.
    void request_stop() noexcept {
        requested_.store(true, std::memory_order_seq_cst);
        WakeRegistration registration{};
        {
            const std::lock_guard<std::mutex> lock(wake_mutex_);
            registration = wake_;
        }
        if (registration.fn != nullptr) {
            registration.fn(registration.context);
        }
    }

private:
    struct WakeRegistration {
        WakeFn fn = nullptr;
        void* context = nullptr;
    };

    std::atomic<bool> requested_{false};
    mutable std::mutex wake_mutex_;
    WakeRegistration wake_{};
};

// The refcounted core both the handle and the thread body share. Everything the thread can
// touch after the handle dies lives here.
class ServiceThreadCore {
public:
    ServiceThreadCore() = default;
    ServiceThreadCore(const ServiceThreadCore&) = delete;
    ServiceThreadCore& operator=(const ServiceThreadCore&) = delete;

    StopToken token;

    // The scope-accounting driver task, parked here so its frame lives exactly as long as
    // the thread accounting it performs (see service_thread.cpp: after its first resume
    // suspends on the finish helper, nothing else holds the task state, so a caller-local
    // Task would destroy the frame under the helper's pending resume). Assigned once by
    // `ServiceThread::start` before any resume runs; destroyed with the core, outside any
    // resume, matching how TaskScope drops finished slot handles.
    runtime::Task<void> accounting_driver;

    [[nodiscard]] bool finished() const noexcept {
        return finished_.load(std::memory_order_seq_cst);
    }

    void record_fault(ThreadFault fault) noexcept {
        fault_ = fault;
    }
    [[nodiscard]] ThreadFault fault() const noexcept {
        return fault_;
    }

    // Called by the thread body frame as it exits, and by the reaper after the join. Wakes
    // every `join` awaiter parked on the condition variable.
    void mark_finished_and_notify() noexcept {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            finished_.store(true, std::memory_order_seq_cst);
        }
        notify_.notify_all();
    }

    std::mutex mutex_;
    std::condition_variable notify_;
    std::thread thread;
    std::atomic<bool> finished_{false};
    // Written once by the thread frame before `mark_finished_and_notify`, read after joining;
    // plain (non-atomic) because the condition-variable handshake orders the access.
    ThreadFault fault_{};
};

} // namespace detail

class ServiceThread {
public:
    using Body = void (*)(void* ctx, detail::StopToken& stop);

    ServiceThread() noexcept = default;
    ~ServiceThread();

    ServiceThread(const ServiceThread&) = delete;
    ServiceThread& operator=(const ServiceThread&) = delete;

    ServiceThread(ServiceThread&& other) noexcept
        : core_(std::move(other.core_)) {
        other.core_.reset();
    }
    ServiceThread& operator=(ServiceThread&& other) noexcept {
        if (this != &other) {
            reset();
            core_ = std::move(other.core_);
            other.core_.reset();
        }
        return *this;
    }

    // Starts `body(ctx, ...)` on a new thread, accounted as one child of `owner` (see the
    // header). `body` must be a plain function pointer (no capturing closure): state travels
    // through `ctx`. Refuses with `ServiceErrorCode::InvalidState` when the scope is closed,
    // cancelled or at capacity, and when `body` is null.
    [[nodiscard]] static std::expected<ServiceThread, ServiceError>
    start(TaskScope& owner, ThreadConfig cfg, Body body, void* ctx);

    // Idempotent; wakes the registered wait. Safe to call on an empty (moved-from) handle.
    void request_stop() noexcept {
        if (core_ != nullptr) {
            core_->token.request_stop();
        }
    }
    [[nodiscard]] bool stop_requested() const noexcept {
        return core_ != nullptr && core_->token.stop_requested();
    }

    // Poll: true once the thread body has exited (not yet reaped - the reap happens in
    // `join`, or by the detached reaper when the handle goes away first).
    [[nodiscard]] bool finished() const noexcept {
        return core_ == nullptr || core_->finished();
    }
    // The fault the body recorded, valid once `finished()` is true. `ThreadFault::clean()`
    // for a handle that never started or was moved from.
    [[nodiscard]] ThreadFault fault() const noexcept {
        return core_ != nullptr ? core_->fault() : ThreadFault{};
    }
    [[nodiscard]] bool valid() const noexcept {
        return core_ != nullptr;
    }

    // Awaits the thread on the completion queue, bounded by `stop_ctx.deadline_seconds` on
    // the clock in `stop_ctx.task` (when the context carries one; without a clock the join is
    // unbounded - documented loudly because a stop that can hang forever is a contract bug).
    // Requests stop first. The deadline is checked on the queue's drain: the awaiting task
    // resumes when the thread finishes (posted by the signalling loop) or at the deadline
    // timer. Cancelling the join's own token abandons the wait the same way, without joining.
    [[nodiscard]] runtime::Task<JoinOutcome> join(StopContext& stop_ctx);

    // Releases the handle without joining: requests stop and hands the live thread (if any)
    // to its refcounted core and detached reaper. Safe on an empty handle.
    void reset() noexcept;

private:
    explicit ServiceThread(std::shared_ptr<detail::ServiceThreadCore> core) noexcept
        : core_(std::move(core)) {}

    std::shared_ptr<detail::ServiceThreadCore> core_;
};

} // namespace tessera::appfw
