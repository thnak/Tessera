// SPDX-License-Identifier: MIT
//
// `ActivityRegistry` / `ActivityGuard`: the "do not suspend while this runs" scope for
// capture/compute/export paths (docs/design/appfw-vs-gpui.md section 9 item 4; GPUI's
// `prevent_idle_sleep` is the shape, the park policy stays with the driver in
// `app/idle_policy.hpp`).
//
// Why this lives in `tessera::app`, beside `IdlePolicy` rather than inside it or in `appfw`:
//
//   * `idle_policy.hpp` is pure arithmetic over doubles (`idle_wait_*_seconds`): no atomics, no
//     mutex, header-only constexpr. A refcount that a capture thread increments while the UI
//     thread reads it cannot stay constexpr, so it cannot live in that header without dragging
//     a lock into every driver translation unit that includes it. The join between the two
//     halves is a pure function in that header (`idle_wait_with_activity_seconds`, taking the
//     already-read `has_active` boolean and the poll cadence), so the policy header stays
//     dependency-free and `constexpr`-testable.
//   * `appfw` is the developer-service layer (ADR-050): its registries (`PressureRegistry`,
//     `ProgressWatchdog`) are borrowed by services and composed by the app's composition root.
//     An activity is not a service registration - it is a statement about the app's own run loop
//     ("this work must not be suspended"), acquired by whoever runs the work, including
//     framework capture/export paths that never see a `ServiceContext`. The reader of the count
//     is the layer-0 window driver (`WindowDevice`), which `appfw` must not name.
//   * `tessera::app` is where the reader lives: the driver owns one registry per `WindowDevice`
//     group, `WindowHost` forwards it, and a capture thread on any layer acquires guards against
//     the borrowed registry pointer. The registry is thread-safe because the producing thread
//     is the one that says "I am active" while the UI thread parks.
//
// Semantics, stated because the alternative is a park nobody can reason about:
//
//   * While at least one guard is held, the driver parks only for the short activity poll
//     (`kActivityPollSeconds` in `idle_policy.hpp`, 10 ms) instead of the full idle clamp, so a
//     suspend (the OS parking the process, a lid close, a platform sleep) that lands on the long
//     park cannot strand the held work: the loop re-checks at the poll cadence and the held work
//     keeps making progress. It does not request a frame and it does not present - the scene may
//     still be settled; it only refuses to sleep through the whole clamp.
//   * Releasing the last guard returns the park to the ordinary idle budget on the next
//     iteration. There is no latch and no hysteresis: the count is the policy.
//
// Threading and allocation: the table is bounded at construction (one allocation); acquire past
// capacity refuses with an inactive guard and a `refused()` counter - the
// `PressureRegistry`/`ProgressWatchdog` refuse-don't-grow shape, because a table that grows
// under load is the failure mode this type exists to avoid. The stamps live in a heap core the
// guard shares with the registry (`ProgressRegistration` shape): the running total and per-slot
// holder counts are atomics in that core, so `has_active()` is one relaxed load, release is
// lock-free except for the slot-freeing last holder, and a release after the registry object
// died writes into kept-alive memory, never a dangling pointer. Acquiring a reason nobody holds
// yet (and freeing the last holder's slot) briefly takes the table mutex to stamp the slot;
// the scan is bounded by the table capacity and runs no callbacks, allocates nothing, and never
// formats. No diagnostic runs on the acquire/release path beyond two relaxed metric stores when
// a metrics registry was supplied.
//
// Lifetime: the registry is a borrowed object the composition root (or the driver, for its own
// group) constructs. Its destructor detaches the live slots (ids zeroed under the mutex), so a
// guard released afterwards finds no live slot and merely settles the kept-alive total. A guard
// is move-only; the moved-from guard is inactive and releases nothing.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string_view>

namespace tessera::diagnostics {
class Logger;
class MetricsRegistry;
} // namespace tessera::diagnostics

namespace tessera::app {

class ActivityRegistry;

namespace detail {
// The heap core a guard shares with its registry (`ProgressRegistration::Core` shape): the
// bounded slot table plus the running total and counters that must stay valid for a release
// that happens after the registry object died. Declared in this header because `ActivityGuard`
// holds a `shared_ptr` to it; the operations on it live in activity_guard.cpp.
struct ActivityCore {
    struct Slot {
        // Atomic because release (any thread, lock-free) searches by id while acquire stamps
        // under the mutex; a plain field read across that boundary would race.
        std::atomic<std::uint64_t> id{0};
        // Written under `mutex` at stamp time; read only by `snapshot()`/`emit_diagnostic()`
        // under the same mutex. Never read lock-free.
        std::string_view reason{};
        std::atomic<std::uint32_t> holders{0};
    };

    std::unique_ptr<Slot[]> slots;
    std::size_t capacity = 1;
    // Stamps slot ids/reasons at acquire, frees a slot at its last release, and serializes
    // `snapshot()`'s walk. Held only for bounded table scans (no callbacks, no allocation).
    mutable std::mutex mutex;
    // The running total `has_active()` reads: one relaxed load on the driver park path.
    std::atomic<std::uint32_t> total{0};
    std::atomic<std::uint64_t> refused{0};
    std::atomic<std::uint64_t> acquires{0};
    std::atomic<std::uint64_t> releases{0};
    // The borrowed metrics registry a release publishes to; the registry's destructor clears it.
    // `metered` spares an unmetered release the lock. Both gauge writers hold `mutex`, so an
    // older total never overwrites a newer one.
    std::atomic<bool> metered{false};
    diagnostics::MetricsRegistry* metrics = nullptr;
    std::size_t active_metric = 0;
};
} // namespace detail

// Move-only RAII hold on one registry slot. Destroying it (or `release()`) drops the hold
// exactly once; a moved-from or already-released guard drops nothing. Safe to release after
// the registry is gone: the shared core outlives the registry through this guard's own
// `shared_ptr`, and the registry zeroed the slot ids when it died, so the release settles the
// kept-alive total and finds no live slot to free.
class ActivityGuard final {
public:
    ActivityGuard() noexcept = default;
    ActivityGuard(const ActivityGuard&) = delete;
    ActivityGuard& operator=(const ActivityGuard&) = delete;

    ActivityGuard(ActivityGuard&& other) noexcept
        : core_(std::move(other.core_)),
          id_(other.id_),
          reason_(other.reason_) {
        other.id_ = 0;
        other.reason_ = {};
    }

    ActivityGuard& operator=(ActivityGuard&& other) noexcept {
        if (this != &other) {
            release();
            core_ = std::move(other.core_);
            id_ = other.id_;
            reason_ = other.reason_;
            other.id_ = 0;
            other.reason_ = {};
        }
        return *this;
    }

    ~ActivityGuard() {
        release();
    }

    // Drops the hold exactly once and leaves the guard inactive. Idempotent: a second call, a
    // call on a moved-from guard, and a call after the registry died all settle the same way.
    // Any thread; lock-free except when this release frees the slot (the last holder) or the
    // registry publishes metrics.
    void release() noexcept;

    [[nodiscard]] bool active() const noexcept {
        return core_ != nullptr && id_ != 0;
    }
    // The borrowed short name this guard was acquired with (empty when inactive). Diagnostics
    // only; the name outlives the guard by the acquirer's contract (a literal, or a member of
    // the acquiring owner).
    [[nodiscard]] std::string_view reason() const noexcept {
        return reason_;
    }

private:
    friend class ActivityRegistry;

    ActivityGuard(std::shared_ptr<detail::ActivityCore> core, std::uint64_t id,
                  std::string_view reason) noexcept
        : core_(std::move(core)),
          id_(id),
          reason_(reason) {}

    std::shared_ptr<detail::ActivityCore> core_;
    std::uint64_t id_ = 0;
    std::string_view reason_{};
};

// One held reason, as a snapshot reads it: the borrowed short name and how many guards hold it
// right now. Names are borrowed (`string_view` over a literal or a member of the acquiring
// owner); the registry keeps no copy. This is the diagnostics shape: names and counts only,
// never payload.
struct ActivityReasonCount {
    std::string_view reason;
    std::uint32_t holders = 0;
};

// A diagnostics snapshot of the registry: the running total, the table capacity, and how many
// distinct reasons are held. `reason_count` is the true distinct count even when the caller's
// span was too small to copy them all (see `snapshot()`).
struct ActivitySnapshot {
    std::uint32_t active_count = 0;
    std::size_t capacity = 0;
    std::size_t reason_count = 0;
};

// The refcounted activity table. Capacity is fixed at construction (one allocation); acquire
// past it returns an inactive guard and bumps `refused()` - never growth, never an exception on
// the acquire path.
//
// `acquire`/`release`, `active_count()` and `has_active()` are any-thread. The optional
// logger/metrics pairs are borrowed (the `ProgressWatchdog` shape): either may be null. With a
// metrics registry supplied, two series are published - the `app.activity.active` gauge (held
// count now) and the `app.activity.refused` counter (cumulative refusals) - by relaxed stores
// on the acquire/release path, never a formatted log line.
class ActivityRegistry final {
public:
    static constexpr std::size_t kDefaultCapacity = 32;

    explicit ActivityRegistry(std::size_t capacity = kDefaultCapacity,
                              diagnostics::Logger* logger = nullptr,
                              diagnostics::MetricsRegistry* metrics = nullptr);
    ~ActivityRegistry();

    ActivityRegistry(const ActivityRegistry&) = delete;
    ActivityRegistry& operator=(const ActivityRegistry&) = delete;

    // Acquires one hold named `reason` (a short borrowed name: "capture", "export", ...; never
    // payload, never a formatted string - the snapshot shows names, not work). An empty reason
    // is refused (an unnamed hold cannot be diagnosed), as is a full table. Refusals return an
    // inactive guard and bump `refused()` (and the metrics counter, when one is attached). Any
    // thread; allocates nothing.
    [[nodiscard]] ActivityGuard acquire(std::string_view reason) noexcept;

    // Whether any guard is currently held. One relaxed atomic load of the core total: the
    // driver's park decision reads this once per iteration and never locks.
    [[nodiscard]] bool has_active() const noexcept {
        return core_->total.load(std::memory_order_relaxed) != 0;
    }
    // How many guards are held right now, summed over every reason.
    [[nodiscard]] std::uint32_t active_count() const noexcept {
        return core_->total.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::size_t capacity() const noexcept {
        return core_->capacity;
    }
    // How many slots hold at least one guard (a bounded scan; diagnostics/tests, never a frame
    // path).
    [[nodiscard]] std::size_t held_slots() const noexcept;

    // Cumulative acquisitions refused (full table or empty reason): the deterministic evidence
    // a test or a diagnostics panel reads, in the `PressureRegistry::refused()` shape.
    [[nodiscard]] std::uint64_t refused() const noexcept {
        return core_->refused.load(std::memory_order_relaxed);
    }
    // Cumulative successful acquisitions and releases, for a diagnostics panel that wants churn
    // ("this reason held 4 000 times") without a log line per hold.
    [[nodiscard]] std::uint64_t acquires() const noexcept {
        return core_->acquires.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t releases() const noexcept {
        return core_->releases.load(std::memory_order_relaxed);
    }

    // Fills `out` (counts only) and copies up to `reasons_size` distinct held reasons into
    // `reasons`, in slot order, aggregating holders of equal names. `reason_count` in the
    // returned snapshot is the true distinct count even when the span is too small to hold them
    // all; a null `reasons` with size 0 is legal and yields only the folded counts. Cold path:
    // takes the table mutex, so a concurrent acquire/release is observed consistently.
    // Allocates nothing.
    [[nodiscard]] ActivitySnapshot snapshot(ActivityReasonCount* reasons,
                                            std::size_t reasons_size) const noexcept;

    // Emits one bounded diagnostic line naming the held reasons and their counts, through the
    // borrowed logger (if any). Names and counts only - never payload. Called explicitly by a
    // diagnostics panel or a test; never on the acquire/release hot path. Returns how many
    // records were written (0 or 1), so a test can assert the line happened.
    std::uint32_t emit_diagnostic() const;

    // The shared core, for a caller that hands guards to a thread which must not borrow the
    // registry object itself. Normally unneeded: `acquire` already returns a guard carrying
    // the core. Exposed for the driver's own park read when the registry is stack-built for a
    // bounded scope.
    [[nodiscard]] const std::shared_ptr<detail::ActivityCore>& core() const noexcept {
        return core_;
    }

private:
    void publish_gauges() noexcept;

    std::shared_ptr<detail::ActivityCore> core_;
    std::uint64_t next_id_ = 1;
    diagnostics::Logger* logger_ = nullptr;
    diagnostics::MetricsRegistry* metrics_ = nullptr;
    std::size_t active_gauge_metric_ = static_cast<std::size_t>(-1);
    std::size_t refused_metric_ = static_cast<std::size_t>(-1);
};

} // namespace tessera::app
