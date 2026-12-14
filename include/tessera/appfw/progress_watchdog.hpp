// SPDX-License-Identifier: MIT
//
// `ProgressWatchdog`: hang/stall detection with cooperative cancellation for heavy services
// (docs/specs/heavy-memory-v1.md section 7's tail; the companion of the pressure detector -
// pressure is *asked* to relieve, a stall is *cancelled*). A producer thread that wedges inside
// a vendor call never comes back to report, and a service whose step loop stops stepping looks
// exactly like a service that is merely idle from the UI thread's side. This type is the honest
// version of "detect that": registrations stamp progress through one atomic, the watchdog samples
// the stamps on its own tick, and a cloned ladder (suspect -> cancel -> abandon) runs per stall
// episode. It is the `live_service` silence watchdog's shape (one-shot re-arm + tick), generalized
// to N registrations behind one host-owned tick.
//
// What this is NOT: a thread killer. A native thread stuck inside a vendor call cannot be safely
// terminated in-process - there is no safe way to unwind another thread's stack - so the ladder's
// last rung *quarantines*: the registration is marked Abandoned and stays accounted (the
// `ServiceThread` core/scope-slot rule: the slot retires only when the thread actually exits).
// Late completions from a quarantined registration are dropped by whoever owns the generation;
// pool slots become reusable only after actual exit or epoch teardown. The framework never kills
// a service for pressure alone (heavy-memory section 7 rule 3 rung 4) - this watchdog cancels
// only for stalls, and pressure degrading is a different act by a different type.
//
// Escalation ladder per episode (idempotent: the cancel action fires once per episode, and any
// progress resets the episode):
//
//   1. silence past `stall_threshold_seconds` -> SuspectedStall: one diagnostic + counter.
//   2. still silent after `grace_seconds` more -> cooperative cancel: the registration's cancel
//      action, and its linked `CancellationSource` with `CancelReason::Watchdog` (distinct from
//      `Timeout`, a caller-set deadline; no exhaustive switch on `CancelReason` exists in-tree,
//      so appending an enumerator broke nothing and the reason a post-mortem reads first is the
//      truthful one).
//   3. still unfinished after `stop_grace_seconds` more -> Abandoned: diagnostic + counter; the
//      registration stays accounted until finished/unregistered. No forced kill (above).
//
// Progress is an atomic sequence (`note_progress()` bumps it; `note_progress(units)` adds units
// too). A registration counts as progressed when the sequence advanced OR the units total rose
// since the last tick - a producer that writes units without sequencing still reads as alive.
// Producers need no clock: the watchdog owns every clock read. `note_progress` is any-thread,
// wait-free and allocation-free (two relaxed atomic adds).
//
// Idle honesty: a capture thread legitimately blocked waiting for the next frame must not
// false-positive. A registration starts expecting progress; `set_expecting_progress(false)` (or
// a `finished` predicate returning true) pauses the ladder for that registration - `IdlePaused`
// mode. Pausing also resets the episode clock at the next tick, so a resumed producer gets its
// full threshold again rather than inheriting the paused age.
//
// Driving. Two honest shapes, both in-tree precedents:
//   * `pump(now_seconds)` - explicit, deterministic (tests and headless drivers stamp the same
//     `ManualClock` the watchdog reads). The caller passes the instant; the watchdog compares
//     against its own samples. (The watchdog's ctor clock is the production source; `pump()`
//     with no argument reads it.)
//   * `start_polling(timers, completions)` - one shared periodic timer in the host; its callback
//     only posts to the borrowed completion queue (the `ObservablePublisher` producer rule), and
//     the UI-thread drain runs `tick()`. `stop_polling()` cancels the timer.
// UI-thread honesty: if the UI thread itself blocks, no same-thread timer fires and no pump
// runs - the watchdog cannot detect its own driver's stall from inside it. The detectable signal
// there is a loop-tick heartbeat stamp (`note_loop_heartbeat()` by the loop; a *separate*
// host/thread compares stamp age). Production policy is DiagnoseOnly/CancelHeavyWork - never
// auto-abort the process; a watchdog that killed its own process would be the failure it exists
// to survive.
//
// Threading: `note_progress`/`set_expecting_progress` are any-thread atomics. Registration,
// `pump`/`tick`, and the cancel actions run on the thread that owns the watchdog (the UI thread
// in production). Cancel actions therefore run on the UI thread: they must be bounded and
// non-blocking (the `PressureSink` contract's twin - a hanging cancel action stalls the tick
// that runs it, and the watchdog can only report it at the next tick). A cancel action that must
// touch producer state posts to the producer's own queue; it never blocks the UI thread.
//
// Registration is one allocating-safe moment (the fn-ptr action + context copy, no `std::function`
// anywhere: the tracker-hook shape, because the action fires from a tick that must stay bounded).
// The table is bounded at construction; a full table refuses (`CapacityExceeded`), never grows.

#pragma once

#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string_view>

namespace tessera::runtime {
class CompletionQueue;
class TimerQueue;
} // namespace tessera::runtime

namespace tessera::diagnostics {
class Logger;
class MetricsRegistry;
} // namespace tessera::diagnostics

namespace tessera::appfw {

// Whether a registration is expected to make progress right now.
enum class ProgressExpectation : std::uint8_t {
    // The producer is working: silence past the threshold is a stall.
    Active,
    // The producer is legitimately waiting (a capture thread parked on its ring): the ladder
    // is paused for this registration and no episode accrues.
    IdlePaused,
};

[[nodiscard]] constexpr std::string_view
progress_expectation_name(ProgressExpectation expectation) noexcept {
    switch (expectation) {
    case ProgressExpectation::Active:
        return "active";
    case ProgressExpectation::IdlePaused:
        return "idle-paused";
    }
    return "unknown";
}

// One registration's place on the ladder (per episode; resets on progress).
enum class StallState : std::uint8_t {
    // Making progress (or not yet silent long enough to suspect).
    Healthy,
    // Silence past the stall threshold: suspected, diagnosed, not yet cancelled.
    Suspected,
    // Cooperative cancel issued; awaiting the stop grace.
    Cancelling,
    // Still unfinished past the stop grace: quarantined, still accounted, never force-killed.
    Abandoned,
};

[[nodiscard]] constexpr std::string_view stall_state_name(StallState state) noexcept {
    switch (state) {
    case StallState::Healthy:
        return "healthy";
    case StallState::Suspected:
        return "suspected";
    case StallState::Cancelling:
        return "cancelling";
    case StallState::Abandoned:
        return "abandoned";
    }
    return "unknown";
}

// Why a registration was refused. `CapacityExceeded` is the bounded-table answer;
// `InvalidRegistration` is a caller bug (empty name, zero threshold - a watchdog that suspects
// instantly over everything is a misconfiguration, not a policy).
enum class WatchdogRegistrationError : std::uint8_t {
    CapacityExceeded,
    InvalidRegistration,
};

[[nodiscard]] constexpr std::string_view
watchdog_registration_error_name(WatchdogRegistrationError error) noexcept {
    switch (error) {
    case WatchdogRegistrationError::CapacityExceeded:
        return "capacity_exceeded";
    case WatchdogRegistrationError::InvalidRegistration:
        return "invalid_registration";
    }
    return "unknown";
}

class ProgressWatchdog;

// One watched unit of work: a producer's progress stamps plus its ladder configuration. The
// stamps are atomics in a heap core the registration handle shares, so `note_progress` after the
// watchdog dies (or after unregistration) writes into a kept-alive core and never dangles - the
// `ServiceThread` core rule.
class ProgressRegistration {
public:
    ProgressRegistration() noexcept = default;
    ProgressRegistration(const ProgressRegistration&) = delete;
    ProgressRegistration& operator=(const ProgressRegistration&) = delete;

    ProgressRegistration(ProgressRegistration&& other) noexcept
        : core_(std::move(other.core_)),
          watchdog_(other.watchdog_),
          id_(other.id_) {
        other.watchdog_ = nullptr;
        other.id_ = 0;
    }

    ProgressRegistration& operator=(ProgressRegistration&& other) noexcept {
        if (this != &other) {
            unregister();
            core_ = std::move(other.core_);
            watchdog_ = other.watchdog_;
            id_ = other.id_;
            other.watchdog_ = nullptr;
            other.id_ = 0;
        }
        return *this;
    }

    // Unregisters; safe after the watchdog is gone (the watchdog detaches its registrations in
    // its destructor, the `PressureRegistration` shape). Does NOT cancel anything: unregistration
    // is the owner's "this work is done/stopped by my own hand" act.
    void unregister() noexcept;

    [[nodiscard]] bool active() const noexcept {
        return watchdog_ != nullptr && id_ != 0;
    }

    // Stamps progress. Any thread, wait-free, allocation-free. `units` is counted work (frames
    // processed, blocks written); a tick counts the registration progressed if either stamp moved.
    void note_progress() noexcept;
    void note_progress(std::uint64_t units) noexcept;

    // Whether the ladder is paused for this work (a capture thread waiting for its next frame).
    // Any thread; takes effect at the next tick, which also re-bases the episode clock so a
    // resumed producer gets a full threshold.
    void set_expecting_progress(bool expecting) noexcept;

    // The ladder state as of the last tick (atomic snapshot; a producer may read it freely).
    [[nodiscard]] StallState state() const noexcept;
    [[nodiscard]] std::uint64_t progress_sequence() const noexcept;
    [[nodiscard]] std::uint64_t units_total() const noexcept;
    // Episodes that reached Abandoned under this registration (still accounted; the slot is the
    // visible cost, exactly as a token-ignoring scope child stays counted).
    [[nodiscard]] std::uint64_t abandoned_episodes() const noexcept;

private:
    friend class ProgressWatchdog;
    struct Core;

    ProgressRegistration(std::shared_ptr<Core> core, ProgressWatchdog* watchdog,
                         std::uint64_t id) noexcept
        : core_(std::move(core)),
          watchdog_(watchdog),
          id_(id) {}

    std::shared_ptr<Core> core_;
    ProgressWatchdog* watchdog_ = nullptr;
    std::uint64_t id_ = 0;
};

// One registration's configuration. Thresholds are seconds on the watchdog's clock, per
// registration: a 60 fps capture loop and a model load do not stall at the same age.
struct ProgressRegistrationConfig {
    // Stable name for diagnostics. Borrowed: must outlive the registration (a literal, or a
    // member of the registering service).
    std::string_view name;
    // Silence longer than this suspects a stall. Must be > 0.
    double stall_threshold_seconds = 5.0;
    // Suspected -> cooperative cancel after this much more silence.
    double grace_seconds = 5.0;
    // Cancelled -> Abandoned after this much more silence (and not finished).
    double stop_grace_seconds = 10.0;
    ProgressExpectation expectation = ProgressExpectation::Active;
    // Optional "work is over" predicate: when it returns true the episode ends (and a finished
    // registration never stalls again). Fn ptr + context (the tracker-hook shape, no
    // `std::function`): the predicate runs on the watchdog's tick thread and must be bounded.
    bool (*finished)(void* context) noexcept = nullptr;
    void* finished_context = nullptr;
    // Optional cooperative-cancel action: invoked once per episode on the watchdog tick thread.
    // Must be bounded/non-blocking (see the header). Fn ptr + context, same reasoning.
    void (*cancel_action)(void* context) noexcept = nullptr;
    void* cancel_context = nullptr;
    // Optional linked cancellation source cancelled with `CancelReason::Watchdog` at the same
    // step. Borrowed pointer to the owner's source; the watchdog does not own its lifetime.
    runtime::CancellationSource* cancel_source = nullptr;
};

struct ProgressWatchdogConfig {
    // Periodic tick period when polling via `start_polling`. 1 s is the desktop cadence: stall
    // thresholds are seconds-scale, and a finer tick only burns wakes.
    double poll_period_seconds = 1.0;
    std::size_t capacity = 32;
};

// The bounded watchdog host. Owns the registration table and the ladder; borrowed clock, and
// optionally a logger/metrics pair for the one-line-per-transition diagnostics (names, sizes and
// ages only - never payload). Either collaborator may be null.
class ProgressWatchdog {
public:
    static constexpr std::size_t kDefaultCapacity = 32;

    ProgressWatchdog(runtime::Clock& clock, ProgressWatchdogConfig config = {},
                     diagnostics::Logger* logger = nullptr,
                     diagnostics::MetricsRegistry* metrics = nullptr);
    ~ProgressWatchdog();

    ProgressWatchdog(const ProgressWatchdog&) = delete;
    ProgressWatchdog& operator=(const ProgressWatchdog&) = delete;

    // Registers one unit of work. The one allocating-safe moment (the core allocation); the
    // steady path (`note_progress`, `pump`) allocates nothing. A full table or an invalid
    // config is an error value, never growth.
    [[nodiscard]] std::expected<ProgressRegistration, WatchdogRegistrationError>
    register_progress(ProgressRegistrationConfig config);

    // Evaluates every registration against `now_seconds` (the deterministic seam; `pump()` with
    // no argument reads the ctor clock). Runs the ladder: suspect, cancel, abandon. UI thread.
    void pump(double now_seconds);
    void pump();

    // Arms the one shared periodic timer: its callback only posts `tick` to the borrowed
    // completion queue (never runs the ladder on the timer thread). Returns false when a queue/
    // timer is null, the period is invalid, or the timer queue refused. Idempotent while armed.
    bool start_polling(runtime::TimerQueue& timers, runtime::CompletionQueue& completions);
    void stop_polling() noexcept;
    [[nodiscard]] bool polling() const noexcept {
        return polling_;
    }

    [[nodiscard]] std::size_t registration_count() const noexcept {
        return count_;
    }
    [[nodiscard]] std::size_t capacity() const noexcept {
        return capacity_;
    }
    [[nodiscard]] std::size_t refused() const noexcept {
        return refused_;
    }
    // Cumulative ladder transitions, for a diagnostics panel and the tests. Suspected counts
    // episodes; cancels counts cancel actions actually issued; abandoned counts quarantines.
    [[nodiscard]] std::uint64_t suspected() const noexcept {
        return suspected_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t cancels_issued() const noexcept {
        return cancels_issued_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t abandoned() const noexcept {
        return abandoned_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t diagnostics_emitted() const noexcept {
        return diagnostics_emitted_.load(std::memory_order_relaxed);
    }

private:
    friend class ProgressRegistration;

    struct Slot {
        std::uint64_t id = 0;
        bool used = false;
        std::shared_ptr<ProgressRegistration::Core> core;
        ProgressRegistrationConfig config;
        // UI-thread ladder bookkeeping (written only in `pump`).
        StallState state = StallState::Healthy;
        double last_progress_seconds = 0.0;
        double state_since_seconds = 0.0;
        std::uint64_t sampled_sequence = 0;
        std::uint64_t sampled_units = 0;
        bool sampled = false;
    };

    bool unregister_id(std::uint64_t id) noexcept;
    // The timer callback's body: posts the tick, never runs it (poll thread rule).
    void post_tick() noexcept;
    void tick_from_queue() noexcept;
    void emit_diagnostic(std::string_view name, StallState state, double age_seconds,
                         std::uint64_t sequence, std::uint64_t units);

    runtime::Clock* clock_ = nullptr;
    ProgressWatchdogConfig config_;
    diagnostics::Logger* logger_ = nullptr;
    diagnostics::MetricsRegistry* metrics_ = nullptr;
    std::size_t suspected_metric_ = static_cast<std::size_t>(-1);
    std::size_t cancels_metric_ = static_cast<std::size_t>(-1);
    std::size_t abandoned_metric_ = static_cast<std::size_t>(-1);

    std::unique_ptr<Slot[]> slots_;
    std::size_t capacity_ = 1;
    std::size_t count_ = 0;
    std::uint64_t next_id_ = 1;
    std::size_t refused_ = 0;
    std::size_t pump_depth_ = 0;

    runtime::TimerQueue* polling_timers_ = nullptr;
    runtime::CompletionQueue* polling_queue_ = nullptr;
    std::optional<runtime::TimerId> polling_timer_;
    bool polling_ = false;
    std::atomic<bool> tick_pending_{false};

    std::atomic<std::uint64_t> suspected_{0};
    std::atomic<std::uint64_t> cancels_issued_{0};
    std::atomic<std::uint64_t> abandoned_{0};
    std::atomic<std::uint64_t> diagnostics_emitted_{0};
};

} // namespace tessera::appfw
