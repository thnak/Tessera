// SPDX-License-Identifier: MIT
//
// `MemoryDeclaration` / `ResourceAdmission`: the three-class memory declaration and the
// cross-service admission control for developer heavy services (docs/specs/heavy-memory-v1.md
// section 4.4). `HeavyBudgetTracker` is per-service enforcement; this type is the cross-service
// *admission* decision made once, at service open, before any byte is allocated: may this service
// join the resident set at all, and what may it hold when it does?
//
// The three classes (the owner's model, with the additive correction stated plainly):
//
//   * `essential_bytes` - the working-set floor: memory the service must hold to remain
//     operational at all (its smallest viable pipeline). Pressure may degrade features, shrink
//     rings toward this floor, or stop the service — it must never evict below it, and essential
//     bytes are never a relieve target.
//   * `reclaimable_bytes` - memory that CAN be released under pressure without breaking
//     correctness: caches, idle pool slots, retained results beyond the newest.
//   * `transient_peak_bytes` - additional short-lived headroom above the resident baseline
//     (staging/scratch during one operation), released when the operation ends.
//
// These are NOT three additive caps the way `HeavyBudget` fields are. The honest algebra:
//
//     resident baseline  = essential + reclaimable        (held, in the worst case, all the time)
//     worst-case envelope = baseline + transient           (touched only while an operation runs)
//
// Reading (a) is the one this type implements: `transient` is *additional* headroom above the
// baseline, not a slice borrowed out of `reclaimable`. The alternative reading (b) — an operation
// borrows reclaimable space for its scratch — would make the envelope smaller but would couple a
// transient spike to a cache trim the pressure path may not be running; the two readings are
// distinguished by what admission guarantees below, and (a)'s guarantee is the one a service can
// plan against: *if you are admitted, your transient peak fits whenever your baseline fits*.
// Registration allocates nothing proportional to the declaration (one fixed table slot); a
// 512 MB envelope is a number in a slot, never a 512 MB allocation.
//
// Admission policy (explicit, small, testable; capacities are ctor config, never invented OS
// numbers — the repo rule is that a fake RAM figure is worse than an honest configuration value):
//
//   class        admitted against                     rule
//   -----------  -----------------------------------  ------------------------------------------
//   essential    `essential_capacity_bytes`           STRICT: sum(admitted essential) + new
//                                                    essential <= capacity, else refused. No
//                                                    overcommit: essential is the floor the
//                                                    resident set cannot go below, so admitting
//                                                    past capacity is admitting a set that
//                                                    cannot all stay operational.
//   reclaimable  `envelope_capacity_bytes` with      OPTIMISTIC: the *baseline* sums (essential
//                `reclaimable_overcommit_permille`   + reclaimable across the resident set) may
//                                                    reach capacity * permille / 1000.
//                                                    Reclaimable is by definition releasable, so
//                                                    overcommitting the baseline is safe: pressure
//                                                    frees it before anything essential moves.
//   transient    envelope headroom                    STRICT at admission, with the reclaimable
//                                                    carve-out stated exactly: projected
//                                                    (essential + transient) sums plus this
//                                                    declaration's reclaimable must fit the
//                                                    unscaled envelope. Admitted *reclaimable*
//                                                    never blocks a transient — pressure frees it
//                                                    first, before any essential or transient
//                                                    byte moves — while this declaration's own
//                                                    reclaimable does block, because it is
//                                                    resident baseline. A transient that only
//                                                    fits by also trimming its OWN reclaimable
//                                                    baseline is NOT admitted as transient: it is
//                                                    admitted as reclaimable, which is the honest
//                                                    spelling of the same bytes, and the
//                                                    overcommit above is what lets it in.
//
// Refusal is an error value with a diagnostic (names/sizes only), never a silent start. The
// composition root maps a refusal to the service's `Failed` start outcome through the existing
// runner semantics — a service whose `start()` sees `AdmissionRefused` returns `Failed`, and the
// runner's required-failure path does the rest; this type owns no runner coupling.
//
// Relationship to `HeavyBudget`: the declaration optionally carries the per-field caps the
// service's tracker enforces (`budget()` below). The composition root builds the tracker from
// the declaration (`make_tracker()`), so the caps a service is admitted under and the caps it is
// enforced under cannot drift. The two types are not merged: the tracker is per-service,
// lock-free, producer-thread accounting; the manager is cross-service, open-time admission on
// the UI/composition thread. `essential` has no tracker field because essential bytes are not
// reserved against — they are admitted, then held.
//
// Pressure interplay: the detector escalates levels and the registry asks sinks by declared
// reclaim priority then largest reclaimable (the level x priority matrix in
// `pressure_registry.hpp`, spec section 7); a sink's `relieve` may only ever release its
// reclaimable portion. Enforcement here is at the accounting level: the manager reads each
// admitted service's live figures (its tracker snapshot) and essential accounting is verified
// unmoved after a relieve; essential is never a relieve target at any priority.
// `total_live_bytes` in the registry stays the sink's total (essential + reclaimable + transient
// live); the class split is what admission and relieve verify against. Priority admission
// meaning: P0 essential counts against the essential wall with no overcommit (true of essential
// at every priority); P1/P2 reclaimable rides the baseline overcommit; P3/P4 transient rides
// the envelope wall exactly as the table above states.
//
// Threading: the manager is composition-root/UI-thread state (admission at open, unregistration
// at stop). Live-class reads are tracker atomics, safe from any thread; the totals the manager
// publishes are checkpoint samples, not a consistent cut (the `snapshot()` rule).

#pragma once

#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/pressure_registry.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string_view>

namespace tessera::diagnostics {
class Logger;
class MetricsRegistry;
} // namespace tessera::diagnostics

namespace tessera::appfw {

// One service's three-class memory declaration (owner model; algebra in the header).
struct MemoryDeclaration {
    std::uint64_t essential_bytes = 0;
    std::uint64_t reclaimable_bytes = 0;
    std::uint64_t transient_peak_bytes = 0;
    // The reclaim-priority declaration (spec section 7's orthogonal axis; the enum lives in
    // `pressure_registry.hpp`): P0 services' essential counts against the essential wall with
    // no overcommit path at all (there is no such path for essential in any case); P1/P2
    // reclaimable rides the overcommit; P3/P4 transient rides the envelope. Default P1 (caches
    // only) for declarations that predate the axis. `restartable` is the P4 opt-in: P4 without
    // it is invalid (`InvalidDeclaration` at admission, `InvalidSink` at sink registration) —
    // a non-restartable service declares P3 as its ceiling, never P4.
    ReclaimPriority priority = ReclaimPriority::P1;
    bool restartable = false;
    // The per-field caps this service's tracker enforces. Empty (all-zero) is legal here —
    // admission is about the three classes; a tracker with no caps is the service's declared
    // "accounted but unbounded" choice (`HeavyBudget::unbounded`). When set, build the tracker
    // from `budget()` so admission and enforcement cannot drift.
    HeavyBudget budget{};

    // The resident baseline: held, in the worst case, all the time.
    [[nodiscard]] std::uint64_t resident_baseline_bytes() const noexcept {
        return essential_bytes + reclaimable_bytes;
    }
    // The worst-case envelope: baseline plus the transient peak. Touched only while an
    // operation runs; never preallocated.
    [[nodiscard]] std::uint64_t worst_case_envelope_bytes() const noexcept {
        return resident_baseline_bytes() + transient_peak_bytes;
    }
    // A declaration with all three classes 0 declares nothing: admission refuses it
    // (`InvalidDeclaration`), because a service admitted with no envelope is a silent no-op —
    // the "undeclared" case `HeavyBudgetTracker`'s `validate` already names.
    [[nodiscard]] bool empty() const noexcept {
        return essential_bytes == 0 && reclaimable_bytes == 0 && transient_peak_bytes == 0;
    }
    // The priority declaration is self-consistent (P4 only with the restartable opt-in).
    [[nodiscard]] bool priority_consistent() const noexcept {
        return priority != ReclaimPriority::P4 || restartable;
    }

    // Hand-written because `HeavyBudget` carries no equality (its fields are spelled out here
    // rather than threading an operator through the tracker header for this one use).
    [[nodiscard]] friend bool operator==(const MemoryDeclaration& lhs,
                                         const MemoryDeclaration& rhs) noexcept {
        return lhs.essential_bytes == rhs.essential_bytes &&
               lhs.reclaimable_bytes == rhs.reclaimable_bytes &&
               lhs.transient_peak_bytes == rhs.transient_peak_bytes &&
               lhs.priority == rhs.priority && lhs.restartable == rhs.restartable &&
               lhs.budget.cpu_pinned_bytes == rhs.budget.cpu_pinned_bytes &&
               lhs.budget.cpu_arena_bytes == rhs.budget.cpu_arena_bytes &&
               lhs.budget.gpu_bytes == rhs.budget.gpu_bytes &&
               lhs.budget.vendor_bytes == rhs.budget.vendor_bytes &&
               lhs.budget.max_leases == rhs.budget.max_leases;
    }
};

// Why an admission was refused. `EssentialCapacity` / `EnvelopeCapacity` are the two strict
// walls; `CapacityExceeded` is the bounded table; `DuplicateService` and `InvalidDeclaration`
// are caller bugs (a second admission under one name would double-count the resident set).
enum class AdmissionErrorKind : std::uint8_t {
    EssentialCapacity,
    EnvelopeCapacity,
    CapacityExceeded,
    DuplicateService,
    InvalidDeclaration,
};

[[nodiscard]] constexpr std::string_view
admission_error_kind_name(AdmissionErrorKind kind) noexcept {
    switch (kind) {
    case AdmissionErrorKind::EssentialCapacity:
        return "essential_capacity";
    case AdmissionErrorKind::EnvelopeCapacity:
        return "envelope_capacity";
    case AdmissionErrorKind::CapacityExceeded:
        return "capacity_exceeded";
    case AdmissionErrorKind::DuplicateService:
        return "duplicate_service";
    case AdmissionErrorKind::InvalidDeclaration:
        return "invalid_declaration";
    }
    return "unknown";
}

// One refusal, as a value: the service name, which wall refused, and the sizes that were
// compared. Names and sizes only — never payload (spec section 8).
struct AdmissionError {
    AdmissionErrorKind kind = AdmissionErrorKind::InvalidDeclaration;
    // Borrowed name (the declaration's service name as passed to `admit`); the diagnostic this
    // error feeds copies it immediately.
    std::string_view service_name;
    std::uint64_t requested_bytes = 0;
    std::uint64_t admitted_total_bytes = 0;
    std::uint64_t capacity_bytes = 0;

    [[nodiscard]] friend bool operator==(const AdmissionError&, const AdmissionError&) = default;
};

// The manager's capacities, explicit ctor config (see the header: never an invented OS figure).
// A 0 capacity disables that wall's strictness only where the header says so: essential 0 means
// "no essential wall" (any essential admits — a host that does not know its floor), envelope 0
// likewise. The default (both 0, overcommit 1000‰ = 1.0x) is therefore "account, refuse only
// duplicates/invalid/full table" — a host opts into walls by configuring them.
struct ResourceAdmissionConfig {
    std::uint64_t essential_capacity_bytes = 0;
    std::uint64_t envelope_capacity_bytes = 0;
    // Reclaimable overcommit in permille (1000 = 1.0x, the envelope itself). Values above 1000
    // admit reclaimable optimistically past the envelope, on the rule that pressure frees it
    // before anything essential moves. 0 collapses reclaimable admission to the envelope wall.
    std::uint32_t reclaimable_overcommit_permille = 1000;
    std::size_t capacity = 32;
};

// The cross-service admission totals at a checkpoint: admitted sums per class plus the live
// figures read from the admitted services' trackers. Admitted is the open-time contract; live is
// what the services actually hold right now (the detector's soft-ceiling corroboration).
struct AdmissionTotals {
    std::uint64_t admitted_essential_bytes = 0;
    std::uint64_t admitted_reclaimable_bytes = 0;
    std::uint64_t admitted_transient_peak_bytes = 0;
    std::uint64_t admitted_envelope_bytes = 0;
    std::uint64_t live_essential_bytes = 0;
    std::uint64_t live_reclaimable_bytes = 0;
    std::uint64_t live_transient_peak_bytes = 0;
    std::uint64_t live_total_bytes = 0;
    // Live GPU bytes charged to the `GpuBytes` field across admitted services (issue #1790); the
    // PressureDetector adds this to the RHI DeviceMemoryStats live figure for its GPU threshold.
    std::uint64_t live_gpu_bytes = 0;
    std::size_t admitted_count = 0;
};

class ResourceAdmission;

// Move-only RAII admission. Destroying it (or `release()`) unadmits the service and frees its
// admission; safe after the manager is gone (the manager detaches its tokens on destruction,
// the `PressureRegistration` shape). Optionally carries the service's tracker so the manager can
// read live class figures and cross-check relieve outcomes (see `attach_tracker`).
class AdmissionToken {
public:
    AdmissionToken() noexcept = default;
    AdmissionToken(const AdmissionToken&) = delete;
    AdmissionToken& operator=(const AdmissionToken&) = delete;

    AdmissionToken(AdmissionToken&& other) noexcept
        : manager_(other.manager_),
          id_(other.id_),
          tracker_(other.tracker_) {
        other.manager_ = nullptr;
        other.id_ = 0;
        other.tracker_ = nullptr;
    }

    AdmissionToken& operator=(AdmissionToken&& other) noexcept {
        if (this != &other) {
            release();
            manager_ = other.manager_;
            id_ = other.id_;
            tracker_ = other.tracker_;
            other.manager_ = nullptr;
            other.id_ = 0;
            other.tracker_ = nullptr;
        }
        return *this;
    }

    ~AdmissionToken() {
        release();
    }

    // Frees the admission. Idempotent, and safe after the manager died.
    void release() noexcept;

    [[nodiscard]] bool active() const noexcept {
        return manager_ != nullptr && id_ != 0;
    }
    // The tracker attached at admission (or later via the manager), or null when the service
    // reports live figures through its own sink instead. Borrowed.
    [[nodiscard]] HeavyBudgetTracker* tracker() const noexcept {
        return tracker_;
    }

private:
    friend class ResourceAdmission;

    AdmissionToken(ResourceAdmission* manager, std::uint64_t id,
                   HeavyBudgetTracker* tracker) noexcept
        : manager_(manager),
          id_(id),
          tracker_(tracker) {}

    ResourceAdmission* manager_ = nullptr;
    std::uint64_t id_ = 0;
    HeavyBudgetTracker* tracker_ = nullptr;
};

// The cross-service admission manager. Bounded table (refuse when full, never grow); one
// diagnostic per refusal through the borrowed logger/metrics (either may be null — the refusal
// is still an error value with counters).
class ResourceAdmission {
public:
    ResourceAdmission(ResourceAdmissionConfig config = {}, diagnostics::Logger* logger = nullptr,
                      diagnostics::MetricsRegistry* metrics = nullptr);
    ~ResourceAdmission();

    ResourceAdmission(const ResourceAdmission&) = delete;
    ResourceAdmission& operator=(const ResourceAdmission&) = delete;

    // Admits `service_name` under `declaration`. Checks, in order: valid (non-empty name,
    // non-empty declaration), not a duplicate, table capacity, the essential wall, then the
    // envelope/transient wall (header policy table). `tracker` is optional: attach the service's
    // tracker so `totals()` reads live figures and relieve cross-checks have a source; null
    // means live figures read 0 for this service (admitted figures still count).
    [[nodiscard]] std::expected<AdmissionToken, AdmissionError>
    admit(std::string_view service_name, const MemoryDeclaration& declaration,
          HeavyBudgetTracker* tracker = nullptr);

    // Reattaches (or detaches, with null) the tracker a live admission reports through. False
    // when the token is not admitted here. UI/composition thread.
    bool attach_tracker(const AdmissionToken& token, HeavyBudgetTracker* tracker) noexcept;

    // Builds the tracker a service enforces under from its declaration's caps — the
    // drift-proof construction the header names. One allocation (the tracker's atomics are
    // inline; the cost is the object itself).
    [[nodiscard]] static std::unique_ptr<HeavyBudgetTracker>
    make_tracker(const MemoryDeclaration& declaration);

    // Checkpoint totals: admitted sums (exact, manager-side) and live sums (tracker atomics,
    // sampled per service — a checkpoint sample, not a consistent cut).
    [[nodiscard]] AdmissionTotals totals() const;

    // Headroom left under each wall right now (admitted sums only; live figures never admit or
    // refuse — admission is an open-time contract).
    [[nodiscard]] std::uint64_t essential_headroom_bytes() const noexcept;
    [[nodiscard]] std::uint64_t envelope_headroom_bytes() const noexcept;

    [[nodiscard]] const ResourceAdmissionConfig& config() const noexcept {
        return config_;
    }
    [[nodiscard]] std::size_t admitted_count() const noexcept {
        return count_;
    }
    [[nodiscard]] std::size_t capacity() const noexcept {
        return capacity_;
    }
    // Cumulative refusals by kind — the deterministic evidence a test or panel reads.
    [[nodiscard]] std::uint64_t refusals(AdmissionErrorKind kind) const noexcept {
        return refusals_[static_cast<std::size_t>(kind)].load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t diagnostics_emitted() const noexcept {
        return diagnostics_emitted_.load(std::memory_order_relaxed);
    }

private:
    friend class AdmissionToken;

    struct Slot {
        std::uint64_t id = 0;
        bool used = false;
        std::string_view name;
        MemoryDeclaration declaration;
        HeavyBudgetTracker* tracker = nullptr;
    };

    bool release_id(std::uint64_t id) noexcept;
    void note_refusal(const AdmissionError& error);
    void emit_diagnostic(const AdmissionError& error);

    ResourceAdmissionConfig config_;
    diagnostics::Logger* logger_ = nullptr;
    diagnostics::MetricsRegistry* metrics_ = nullptr;
    std::size_t refusals_metric_ = static_cast<std::size_t>(-1);

    std::unique_ptr<Slot[]> slots_;
    std::size_t capacity_ = 1;
    std::size_t count_ = 0;
    std::uint64_t next_id_ = 1;
    std::atomic<std::uint64_t> refusals_[5]{};
    std::atomic<std::uint64_t> diagnostics_emitted_{0};
};

} // namespace tessera::appfw
