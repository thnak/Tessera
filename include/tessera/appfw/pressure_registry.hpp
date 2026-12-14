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
#include <memory>
#include <string_view>

namespace tessera::appfw {

// How hard the pressure is (spec section 7 rule 2). The service applies the lowest rung of its
// ladder that restores headroom and stops: `Advisory` trims caches, `High` also shrinks idle
// pool slots and may degrade a stage, `Critical` is the device reporting it cannot continue
// allocating for this service.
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

// One service's pressure answer, as the registry sees it - the same shape as
// `rendering::memory::EvictableCache`, with service semantics (spec section 7 rule 1).
struct PressureSink {
    // Stable name for the diagnostic and the tests. Borrowed: the name must outlive the
    // registration (a string literal, or a member of the registering service).
    std::string_view name;
    // Live bytes the service holds under its budget right now. Called once per pressure event
    // and once per `total_live_bytes`, never per frame.
    std::function<std::uint64_t()> live_bytes;
    // Applies the lowest ladder rung that restores headroom at `level` and returns the bytes
    // released. CONTRACT (spec section 7 rule 4): this may drop caches and idle slots only. It
    // must never release, shrink or invalidate memory behind an outstanding lease - a slot handed
    // to the GPU or an OS producer returns by completion, not by pressure. A service that cannot
    // tell what is in flight must not register for the trim rungs.
    std::function<std::uint64_t(PressureLevel)> relieve;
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
    // nothing" is different from "not asked".
    std::uint32_t sinks_asked = 0;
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

private:
    friend class PressureRegistry;

    PressureRegistration(PressureRegistry* registry, std::uint64_t id) noexcept
        : registry_(registry),
          id_(id) {}

    PressureRegistry* registry_ = nullptr;
    std::uint64_t id_ = 0;
};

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
    // full registry or an invalid sink is an error value, never a growth.
    [[nodiscard]] std::expected<PressureRegistration, PressureRegistrationError>
    register_sink(PressureSink sink);

    // Asks every registered sink at `level`, largest live-bytes first (registration order breaks
    // ties, so the sequence is total and reproducible - the `MemoryPressure` rule), summing what
    // they release. Never touches in-flight leases: see `PressureSink::relieve`'s contract.
    // Allocates nothing on the steady path. `relieve` is not reentrant: a callback that calls
    // `relieve` again gets the inner pass, and the outer pass stops (its snapshot is stale);
    // unregistration and registration from a callback are both safe.
    [[nodiscard]] PressureRelief relieve(PressureLevel level);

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

private:
    friend class PressureRegistration;

    struct Slot {
        std::uint64_t id = 0;
        bool used = false;
        // Set while a `relieve` pass is running and this slot was unregistered: the slot is
        // nulled so the pass skips it, and compacted when the pass ends (the
        // `Observable::remove` shape).
        PressureSink sink;
    };
    struct Pending {
        std::uint64_t id = 0;
        std::uint64_t live = 0;
    };

    // Lock-free by threading contract (see the header): caller-owned, UI-thread only.
    bool unregister_id(std::uint64_t id) noexcept;
    [[nodiscard]] bool is_registered(std::uint64_t id) const noexcept;
    void compact() noexcept;

    std::unique_ptr<Slot[]> slots_;
    // Scratch for the largest-first order, sized at construction so `relieve` allocates nothing.
    std::unique_ptr<Pending[]> pending_;
    std::size_t capacity_ = 1;
    std::size_t count_ = 0;
    std::uint64_t next_id_ = 1;
    std::size_t refused_ = 0;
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
