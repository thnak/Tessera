// SPDX-License-Identifier: MIT
//
// `PressureRegistry`: the developer-service side of the memory-pressure protocol
// (docs/specs/heavy-memory-v1.md section 7). A heavy service registers a sink - a live-bytes query
// plus a level callback - and the composition root asks the registry to relieve pressure at a
// level. The registry asks sinks largest-live-first, passes the level through, and sums what they
// release. It never touches in-flight work itself: that is the sink's contract, stated below,
// because only the service knows what is in flight.
//
// This is the appfw counterpart of `rendering::memory::MemoryPressure` (framework caches), not a
// replacement for it. The two registries answer different events: the rendering one evicts
// rebuildable caches after an allocation failure (memory-model-v1 section 7, evict-and-retry-once);
// this one asks services to trim, shrink what is idle, or degrade a stage (spec section 7's
// ladder). A host under real pressure calls both; neither knows about the other, and the layers
// stay clean (appfw must not name rendering types).
//
// Ownership: the registry is a borrowed object the composition root constructs and hands to
// services (the `CompletionQueue` shape), not an `Application`-owned built-in. `Application` has
// no memory-pressure event of its own - the OS hint arrives as `hal::OsEventType::MemoryPressure`
// and carries no level, so mapping a hint to a `PressureLevel` stays composition-root policy in
// this slice (see the spec's section 7 note); a service that needs the registry resolves it at
// `start()` like any other injected dependency. Registration is the one allocating operation (it
// copies the sink's `std::function`s once); `relieve`, `total_live_bytes` and unregistration on
// the steady path allocate nothing.
//
// Admission interplay (spec section 4.4): a sink's `relieve` may only ever release the service's
// *reclaimable* portion — essential bytes are the working-set floor and are never a relieve
// target, whatever the level. `ResourceAdmission` cross-checks this at the accounting level
// (live essential accounting does not move under pressure; only the reclaimable figure falls).
// `live_bytes` stays the sink's total (essential + reclaimable + transient live); the ordering
// and the stop rule live in `relieve`'s contract below.
//
// Threading: the registry is UI-thread state. Registration, unregistration and `relieve` run on
// the thread that owns the services' lifecycle; a producer thread reports through its own
// `HeavyBudgetTracker` counters, which the sink's `live_bytes` query reads. A sink may unregister
// itself (or another sink) from inside its own `relieve` callback: the callback list is
// snapshotted before any sink runs, and a sink unregistered before its turn is not called.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::appfw {

// How hard the pressure is (spec section 7 rule 2). The service applies the lowest rung of its
// ladder that restores headroom and stops: `Advisory` trims caches, `High` also shrinks idle
// pool slots and may degrade a stage, `Critical` is the device reporting it cannot continue
// allocating for this service. This is one of three orthogonal axes (spec section 7): pressure
// LEVEL (how hard), reclaim PRIORITY (what may be touched, declared per sink below), and stall
// state (the progress watchdog's axis, unrelated to either).
enum class PressureLevel : std::uint8_t {
    Advisory,
    High,
    Critical,
};

[[nodiscard]] constexpr std::string_view pressure_level_name(PressureLevel level) noexcept {
    switch (level) {
    case PressureLevel::Advisory:
        return "advisory";
    case PressureLevel::High:
        return "high";
    case PressureLevel::Critical:
        return "critical";
    }
    return "unknown";
}

// What a service permits pressure to do to it, declared at registration (spec section 7's
// reclaim-priority axis - orthogonal to `PressureLevel`, which says how hard the pressure is).
// Priority is a SERVICE-level declaration, never a sink-improvised choice: the registry reads
// the level and the declared priority together through the matrix in `reclaim_rung_for`, and a
// sink cannot escalate itself past its declaration.
//
//   P0 - never reclaim. The framework must not even ask beyond reporting: the registry never
//        invokes `relieve` on a P0 sink at any level. Its live bytes still count in totals and
//        headroom math (they are resident; they are simply not a source).
//   P1 - reclaim non-essential caches only (the trim rung, at every level).
//   P2 - reduce caches and buffers (trim, then shrink-on-return caps at High+).
//   P3 - pause the workload and release large resources (degrade; at High+).
//   P4 - unload/shutdown allowed, but ONLY where the service is designed restartable
//        (`restartable == true`, the explicit opt-in below): at High only as a second pass
//        after P1-P3 were asked and headroom is still short; at Critical on the first pass.
//        A P4 declaration without `restartable` is invalid at registration. A non-restartable
//        service behaves as a P3 ceiling, never P4 — its declaration must *say* P3.
//
// Essential bytes (section 4.4's three-class declaration) are never reclaimable at ANY priority:
// a P2/P3/P4 sink's relieve may release only the service's reclaimable portion. Enforcement is
// at the accounting level — `ResourceAdmission` verifies live essential accounting is unmoved
// after a relieve — so the contract here is the sink's own honesty about which bytes it drops.
enum class ReclaimPriority : std::uint8_t {
    P0,
    P1,
    P2,
    P3,
    P4,
};

[[nodiscard]] constexpr std::string_view reclaim_priority_name(ReclaimPriority priority) noexcept {
    switch (priority) {
    case ReclaimPriority::P0:
        return "P0";
    case ReclaimPriority::P1:
        return "P1";
    case ReclaimPriority::P2:
        return "P2";
    case ReclaimPriority::P3:
        return "P3";
    case ReclaimPriority::P4:
        return "P4";
    }
    return "unknown";
}

// The rung a sink is asked at, given the pressure level and its declared priority (the matrix,
// spec section 7). `None` means "do not ask this sink now" (P0 always; P4 at Advisory; P4 at
// High on the first pass). The sink's `relieve` receives the *rung* it may apply, not the raw
// level — so a P3 sink asked at High is told to pause, and a P1 sink is told to trim, by the
// registry, not by its own reading of the level.
enum class ReclaimRung : std::uint8_t {
    None,
    // Drop caches / retained results only. Never touches buffers, never pauses.
    CacheTrim,
    // Shrink buffers/caps on return, trim retained results. No pause.
    BufferShrink,
    // Pause the workload and release large resources (degrade the stage).
    PauseAndRelease,
    // Unload/shutdown (restartable services only; the `stop` the sink's owner drives).
    Unload,
};

[[nodiscard]] constexpr std::string_view reclaim_rung_name(ReclaimRung rung) noexcept {
    switch (rung) {
    case ReclaimRung::None:
        return "none";
    case ReclaimRung::CacheTrim:
        return "cache_trim";
    case ReclaimRung::BufferShrink:
        return "buffer_shrink";
    case ReclaimRung::PauseAndRelease:
        return "pause_and_release";
    case ReclaimRung::Unload:
        return "unload";
    }
    return "unknown";
}

// Sink state for automatic recovery (ADR-138 section 9.1): Active -> Paused (warm, watchdog
// IdlePaused) -> Resuming (inside the resume callback) -> Active. `Unload` is not resumable.
enum class PressureSinkState : std::uint8_t {
    Active,
    Paused,
    Resuming,
};

[[nodiscard]] constexpr std::string_view
pressure_sink_state_name(PressureSinkState state) noexcept {
    switch (state) {
    case PressureSinkState::Active:
        return "active";
    case PressureSinkState::Paused:
        return "paused";
    case PressureSinkState::Resuming:
        return "resuming";
    }
    return "unknown";
}

// The level x priority matrix (total: every pair has an answer - spec section 7):
//
//   priority | Advisory      | High                       | Critical
//   -------- | ------------- | -------------------------- | --------------------------
//   P0       | None          | None                       | None
//   P1       | CacheTrim     | CacheTrim                  | CacheTrim
//   P2       | CacheTrim     | BufferShrink               | BufferShrink
//   P3       | CacheTrim     | PauseAndRelease            | PauseAndRelease
//   P4       | CacheTrim     | PauseAndRelease (pass 1),  | Unload (pass 1)
//            |               | Unload (pass 2, if short)  |
//
// `second_pass` is the registry's internal marker for the High/P4 row: the caller (detector/
// registry pass) asks P4 sinks at PauseAndRelease first, and only if the episode's needed bytes
// are still unmet asks them again at Unload. `reclaim_rung_for` returns the FIRST-pass rung;
// `PressureRegistry::relieve` owns the second pass (see its contract). Justification for the
// one asymmetry (P4/High): unloading is the most destructive act on the ladder, so at High it
// is earned by an exhausted first pass; at Critical the device cannot continue allocating, so
// waiting for a second pass would only prolong the failure — restartable P4 unloads at once.
[[nodiscard]] constexpr ReclaimRung reclaim_rung_for(PressureLevel level,
                                                     ReclaimPriority priority) noexcept {
    switch (priority) {
    case ReclaimPriority::P0:
        return ReclaimRung::None;
    case ReclaimPriority::P1:
        return ReclaimRung::CacheTrim;
    case ReclaimPriority::P2:
        return level == PressureLevel::Advisory ? ReclaimRung::CacheTrim
                                                : ReclaimRung::BufferShrink;
    case ReclaimPriority::P3:
        return level == PressureLevel::Advisory ? ReclaimRung::CacheTrim
                                                : ReclaimRung::PauseAndRelease;
    case ReclaimPriority::P4:
        switch (level) {
        case PressureLevel::Advisory:
            return ReclaimRung::CacheTrim;
        case PressureLevel::High:
            return ReclaimRung::PauseAndRelease; // first pass; Unload is the second pass
        case PressureLevel::Critical:
            return ReclaimRung::Unload;
        }
        return ReclaimRung::CacheTrim;
    }
    return ReclaimRung::None;
}

// One service's pressure answer, as the registry sees it - the same shape as
// `rendering::memory::EvictableCache`, with service semantics (spec section 7 rule 1).
struct PressureSink {
    // Stable name for the diagnostic and the tests. Borrowed: the name must outlive the
    // registration (a string literal, or a member of the registering service).
    std::string_view name;
    // Live bytes the service holds under its budget right now, total (essential + reclaimable +
    // transient live). Called once per pressure event and once per `total_live_bytes`, never per
    // frame.
    std::function<std::uint64_t()> live_bytes;
    // Live RECLAIMABLE bytes right now (the portion a relieve may touch; section 4.4). The
    // ordering key (largest-reclaimable-first) and the stop-at-sufficient accounting read this,
    // not `live_bytes`. Empty (the default) means "unknown": the sink orders by its total live
    // bytes and may be asked for any rung its priority allows — the pre-priority behaviour,
    // kept for sinks that have not split their classes yet. A P0 sink's reclaimable figure is
    // still read for totals/headroom math, never as an ordering source (P0 is never asked).
    std::function<std::uint64_t()> live_reclaimable_bytes;
    // Applies the rung `reclaim_rung_for(level, priority)` granted and returns the bytes
    // released. CONTRACT (spec section 7 rule 4): reclaimable bytes only - essential bytes are
    // never released at any priority, and it must never release, shrink or invalidate memory
    // behind an outstanding lease (a slot handed to the GPU or an OS producer returns by
    // completion, not by pressure). A service that cannot tell what is in flight must not
    // register for the trim rungs. `PauseAndRelease` (P3/P4 pause) is NOT cancellation: the
    // workload pauses and its progress expectation drops (`ProgressWatchdog` idle mode), so a
    // pressure pause never reads as a stall. `Unload` stops the service through the owner's own
    // stop path (runner semantics, required=false services) — the registry never stops anything
    // itself.
    std::function<std::uint64_t(ReclaimRung)> relieve;
    // Optional automatic recovery: called in reverse relieve order, at most one sink per tick,
    // when the detector's committed level leaves the pause zone. `previous` is the pausing rung.
    // The sink re-admits its `ResourceAdmission` declaration before reloading and returns true
    // when Active again, false when admission refused or reload failed (stays Paused, counted,
    // one diagnostic, retried after a quiet interval with backoff). Empty = app-explicit only.
    std::function<bool(ReclaimRung)> resume;
    // The declared reclaim priority (above). Default P1: the least surprising pre-priority
    // behaviour (caches only, asked at every level) for sinks that have not declared yet.
    ReclaimPriority priority = ReclaimPriority::P1;
    // The P4 opt-in: true only where the service is designed to be unloaded and restarted by
    // its owner. P4 with this false is invalid at registration (`InvalidSink`).
    bool restartable = false;
};

// Why a registration was refused. `CapacityExceeded` is the bounded-table answer (the
// `BackgroundCoordinator` shape: refuse, never grow); `InvalidSink` is a caller bug (an empty
// name or a missing callback - a sink that cannot answer `live_bytes` cannot be asked honestly).
enum class PressureRegistrationError : std::uint8_t {
    CapacityExceeded,
    InvalidSink,
};

[[nodiscard]] constexpr std::string_view
pressure_registration_error_name(PressureRegistrationError error) noexcept {
    switch (error) {
    case PressureRegistrationError::CapacityExceeded:
        return "capacity_exceeded";
    case PressureRegistrationError::InvalidSink:
        return "invalid_sink";
    }
    return "unknown";
}

// What one `relieve` did, for the diagnostic and the tests - the `PressureResult` shape of the
// rendering registry, with the level echoed so a caller can log one line per event.
struct PressureRelief {
    // Bytes released, summed over the sinks that were asked.
    std::uint64_t released_bytes = 0;
    // How many sinks were asked. A sink that released nothing still counts: "asked and had
    // nothing" is different from "not asked". Sinks the stop rule skipped (needed bytes already
    // met, or P0, or not eligible at this level) count in neither field: `sinks_total` minus
    // `sinks_asked` is exactly "not asked", so the pair distinguishes all three honestly.
    std::uint32_t sinks_asked = 0;
    // How many sinks were registered when the pass ran.
    std::uint32_t sinks_total = 0;
    // True when the stop-at-sufficient rule ended the pass before every eligible sink was asked
    // (released >= needed). False for the ask-everyone wrapper and for passes that exhausted.
    bool stopped_early = false;
    // The level the sinks were asked at.
    PressureLevel level = PressureLevel::Advisory;
    // True when something was released, so the caller's one allowed retry (spec section 4.3) can
    // succeed. False when nothing was released: a retry that cannot succeed only burns the
    // attempt.
    [[nodiscard]] bool should_retry() const noexcept {
        return released_bytes > 0;
    }
};

class PressureRegistry;

// Move-only RAII registration. Destroying it (or `unregister()`) removes the sink; safe to
// release after the registry is gone (the registry detaches its registrations when it dies, so
// the release is then a no-op rather than a dangling unlink - the `Observable::Subscription`
// shape). A service holds one per registered sink and releases it in `stop()`.
class PressureRegistration {
public:
    PressureRegistration() noexcept = default;
    PressureRegistration(const PressureRegistration&) = delete;
    PressureRegistration& operator=(const PressureRegistration&) = delete;

    PressureRegistration(PressureRegistration&& other) noexcept
        : registry_(other.registry_),
          id_(other.id_) {
        other.registry_ = nullptr;
        other.id_ = 0;
    }

    PressureRegistration& operator=(PressureRegistration&& other) noexcept {
        if (this != &other) {
            unregister();
            registry_ = other.registry_;
            id_ = other.id_;
            other.registry_ = nullptr;
            other.id_ = 0;
        }
        return *this;
    }

    ~PressureRegistration() {
        unregister();
    }

    // Idempotent, and safe from inside a `relieve` callback (including this registration's own
    // sink). Unregistering a sink whose turn in a running `relieve` has not come yet means it is
    // not called in that pass.
    void unregister() noexcept;

    [[nodiscard]] bool active() const noexcept {
        return registry_ != nullptr && id_ != 0;
    }
    [[nodiscard]] PressureSinkState state() const noexcept;
    // App override: clears a pressure pause so no automatic resume is offered (called by
    // `CapturePressureHost::resume()`). No-op unless currently Paused.
    void mark_active() noexcept;

private:
    friend class PressureRegistry;

    PressureRegistration(PressureRegistry* registry, std::uint64_t id) noexcept
        : registry_(registry),
          id_(id) {}

    PressureRegistry* registry_ = nullptr;
    std::uint64_t id_ = 0;
};

struct PressureResumeResult;

// The bounded registry of developer-service pressure sinks. Capacity is fixed at construction
// (one allocation); registration past it refuses with `CapacityExceeded` rather than growing -
// the `BackgroundCoordinator` rule, because a pressure table that grows under pressure is the
// failure mode this type exists to avoid.
class PressureRegistry {
public:
    static constexpr std::size_t kDefaultCapacity = 32;

    explicit PressureRegistry(std::size_t capacity = kDefaultCapacity);
    ~PressureRegistry();

    PressureRegistry(const PressureRegistry&) = delete;
    PressureRegistry& operator=(const PressureRegistry&) = delete;

    // Registers `sink`. The one path that may allocate (copying the sink's functors, once). A
    // full registry or an invalid sink is an error value, never a growth. Invalid includes P4
    // without `restartable` (the declaration is self-contradictory: unloading a service that
    // cannot restart is a kill the owner never opted into).
    [[nodiscard]] std::expected<PressureRegistration, PressureRegistrationError>
    register_sink(PressureSink sink);

    // Asks sinks at `level` until `needed_bytes` have been released (stop-at-sufficient: the
    // episode's need, computed by the admission manager/detector, bounds the pass - sinks past
    // sufficiency are simply not asked, honestly reported in `PressureRelief`). Order:
    // priority ascending (P1 before P2 before P3 before P4 - least destructive first), then
    // largest reclaimable first (registration order breaks ties). P0 sinks are never asked.
    // At High, restartable P4 sinks are asked PauseAndRelease on the first pass and Unload on a
    // second pass only if the need is still unmet; at Critical they unload on the first pass
    // (`reclaim_rung_for`). `needed_bytes == UINT64_MAX` (the `relieve(level)` wrapper) asks
    // every eligible sink, the pre-priority behaviour. Never touches essential bytes or
    // in-flight leases: see `PressureSink::relieve`'s contract. Allocates nothing on the steady
    // path. `relieve` is not reentrant: a callback that calls `relieve` again gets the inner
    // pass, and the outer pass stops (its snapshot is stale); unregistration and registration
    // from a callback are both safe.
    [[nodiscard]] PressureRelief relieve(PressureLevel level, std::uint64_t needed_bytes,
                                         double now_seconds = -1.0);
    // The ask-everyone wrapper: `needed_bytes == UINT64_MAX`.
    [[nodiscard]] PressureRelief relieve(PressureLevel level) {
        return relieve(level, std::numeric_limits<std::uint64_t>::max());
    }
    // Offers automatic resume to at most one paused sink whose pause level has been left
    // (`current_level` nullopt = Normal), in reverse relieve order. `retry_backoff_seconds` is
    // the first refusal delay, doubled per retry/flap up to `max_backoff_seconds`; a re-pause
    // within `flap_window_seconds` of a successful resume starts at twice the base delay.
    [[nodiscard]] PressureResumeResult resume_one(std::optional<PressureLevel> current_level,
                                                  double now_seconds,
                                                  double retry_backoff_seconds = 15.0,
                                                  double max_backoff_seconds = 120.0,
                                                  double flap_window_seconds = 30.0);

    [[nodiscard]] std::uint64_t total_live_bytes();
    [[nodiscard]] std::size_t sink_count() const noexcept {
        return count_;
    }
    [[nodiscard]] std::size_t capacity() const noexcept {
        return capacity_;
    }
    // Cumulative registrations refused (full table or invalid sink): the deterministic evidence
    // a test or a diagnostics panel reads.
    [[nodiscard]] std::size_t refused() const noexcept {
        return refused_;
    }
    [[nodiscard]] std::uint64_t resumed() const noexcept {
        return resumed_;
    }
    [[nodiscard]] std::uint64_t resume_refused() const noexcept {
        return resume_refused_;
    }
    [[nodiscard]] std::size_t paused_count() const noexcept;

private:
    friend class PressureRegistration;

    enum class SlotState : std::uint8_t { Active, Paused, Resuming };

    struct Slot {
        std::uint64_t id = 0;
        bool used = false;
        PressureSink sink;
        std::string owned_name; // copy for the refusal diagnostic, safe if the sink unregisters
        SlotState state = SlotState::Active;
        ReclaimRung paused_rung = ReclaimRung::None;
        double paused_at_seconds = -1.0;
        double last_resumed_seconds = -1.0;
        double resume_backoff_seconds = 0.0;
        double next_resume_seconds = -1.0;
        bool flap_penalty_applied = false;
    };
    struct Pending {
        std::uint64_t id = 0;
        std::uint64_t live = 0;
        std::uint64_t reclaimable = 0;
        std::uint8_t priority_rank = 0;
        bool has_reclaimable = false;
    };

    // Lock-free by threading contract (see the header): caller-owned, UI-thread only.
    bool unregister_id(std::uint64_t id) noexcept;
    [[nodiscard]] bool is_registered(std::uint64_t id) const noexcept;
    void mark_relieve_rung(std::uint64_t id, ReclaimRung rung, double now_seconds) noexcept;
    void compact() noexcept;

    std::unique_ptr<Slot[]> slots_;
    // Scratch for the largest-first order, sized at construction so `relieve` allocates nothing.
    std::unique_ptr<Pending[]> pending_;
    std::unique_ptr<Pending[]> resume_pending_;
    std::size_t capacity_ = 1;
    std::size_t count_ = 0;
    std::uint64_t next_id_ = 1;
    std::size_t refused_ = 0;
    std::uint64_t resumed_ = 0;
    std::uint64_t resume_refused_ = 0;
    // Depth of nested `relieve` passes currently running (0 when idle). A pass that finds a
    // deeper pass has run stops: its snapshot is stale, and the deeper pass already asked every
    // live sink. Unregistration defers reclamation while the depth is non-zero.
    std::size_t relieve_depth_ = 0;
};

// No `kServiceId` and no builtin-manifest entry in this slice, deliberately. Registration is
// composition-root C++ work - a sink is two `std::function`s over a service's internals, which
// TSX cannot express - and a TSX `relieve` verb without a TSX registration path would expose
// half the protocol. A `Service` facade (scalar `live_bytes` observable, `relieve` method) is a
// follow-up slice once a TSX surface has a use for it; until then the registry is ctor-injected
// C++ state, like `CompletionQueue`.

} // namespace tessera::appfw
