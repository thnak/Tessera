// SPDX-License-Identifier: MIT
//
// `HeavyBudget` / `HeavyBudgetTracker`: the declared-budget accounting for developer-owned heavy
// services (docs/specs/heavy-memory-v1.md sections 4 and 5). A service declares one budget at
// open; every large allocation it wants to make is reserved against it first. A refusal is an
// error value with a counter behind it - never silent growth, never a `malloc` fallback, never a
// block (spec section 4.3).
//
// One tracker per service. `reserve`/`release` are called from whichever thread allocates (a
// capture callback, a compute thread); the UI thread reads snapshots. All state is atomics, so no
// path locks and no path allocates.
//
// 0 means "not budgeted" for a field, explicitly: a service that sets `gpu_bytes = 0` has said it
// does not charge GPU memory through this tracker (the RHI's own `DeviceMemoryStats` account for
// it, spec section 4.1), and reserving against that field always succeeds - but is still counted,
// so the live figure exists for diagnostics either way. An unbounded field is a declared choice,
// not an accident; `validate` reports a budget where every field is 0, because that service has
// declared nothing.
//
// Diagnostic: a refusal increments `allocations_rejected` in the snapshot and sets
// `last_refusal()`. That pair is the structured diagnostic the tracker itself emits (field,
// requested, live, budget - names and sizes only, never payload, spec section 8). The structured
// log/metrics emission of section 4.3 lives one layer up, in the `PressureDetector`
// (`pressure_detector.hpp`): the tracker must stay allocation-free, which a formatted log line is
// not, so a `BudgetExceeded` refusal invokes the optional borrowed refusal hook below - a plain
// fn ptr + context the detector registers - and the detector formats the line on the UI thread
// after the escalation lands. `InvalidAmount` never invokes the hook: it is a caller bug
// (spec section 7: refusal = High applies to `BudgetExceeded` only).
//
// Retention observability (docs/design/appfw-vs-gpui.md section 9 item 1): aggregate live bytes
// cannot say *which* reservation still holds them, so an optional retention hook reports every
// successful reserve/release as a value (field, amount, live-after - names and sizes only, never
// payload, spec section 8). Same seam shape as the refusal hook: a plain fn ptr + context, invoked
// synchronously on the reserving/releasing thread after the counters move, allocation-free and
// lock-free on the steady path. A diagnostic that needs "this lease is still held" registers it; a
// production build that registers nothing pays one atomic load per reserve/release.
//
// Layering with admission (`memory_admission.hpp`, spec section 4.4): this tracker is
// per-service enforcement. Cross-service *admission* — may the service join the resident set at
// all, under its essential/reclaimable/transient declaration — is `ResourceAdmission`'s job, and
// the caps a service is admitted under are the caps it is enforced under (build the tracker from
// the declaration via `ResourceAdmission::make_tracker`). The tracker deliberately knows nothing
// about other services, capacity walls, or the three classes.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

namespace tessera::appfw {

// Which budget field a reservation charges. The first four are byte fields; `Leases` counts
// outstanding pool slots across all of the service's rings (spec section 4, `max_leases`).
enum class HeavyBudgetField : std::uint8_t {
    CpuPinnedBytes,
    CpuArenaBytes,
    GpuBytes,
    VendorBytes,
    Leases,
};

inline constexpr std::size_t kHeavyBudgetFieldCount = 5;

[[nodiscard]] constexpr std::string_view heavy_budget_field_name(HeavyBudgetField field) noexcept {
    switch (field) {
    case HeavyBudgetField::CpuPinnedBytes:
        return "cpu_pinned_bytes";
    case HeavyBudgetField::CpuArenaBytes:
        return "cpu_arena_bytes";
    case HeavyBudgetField::GpuBytes:
        return "gpu_bytes";
    case HeavyBudgetField::VendorBytes:
        return "vendor_bytes";
    case HeavyBudgetField::Leases:
        return "max_leases";
    }
    return "unknown";
}

// The budget a heavy service declares at open (spec section 4). All byte fields are caps in
// bytes; `max_leases` caps outstanding pool slots (1 = one slot; the amount is a count, not
// bytes). 0 in any field means that field is not budgeted (see the header comment) - except that
// a budget with every field 0 budgets nothing, and `validate` says so.
//
// `ring_depths` from the spec text is deliberately not a field here: this slice's reference
// consumer (the capture pipeline) derives its ring depth from its own config, and a tracker field
// the pipeline cannot fill would be a number nobody checks.
struct HeavyBudget {
    std::uint64_t cpu_pinned_bytes = 0;
    std::uint64_t cpu_arena_bytes = 0;
    std::uint64_t gpu_bytes = 0;
    std::uint64_t vendor_bytes = 0;
    std::uint64_t max_leases = 0;

    // The cap for `field`, or 0 when the field is not budgeted.
    [[nodiscard]] std::uint64_t limit(HeavyBudgetField field) const noexcept {
        switch (field) {
        case HeavyBudgetField::CpuPinnedBytes:
            return cpu_pinned_bytes;
        case HeavyBudgetField::CpuArenaBytes:
            return cpu_arena_bytes;
        case HeavyBudgetField::GpuBytes:
            return gpu_bytes;
        case HeavyBudgetField::VendorBytes:
            return vendor_bytes;
        case HeavyBudgetField::Leases:
            return max_leases;
        }
        return 0;
    }

    // True when no field carries a cap: the service declared a budget record and put nothing in
    // it. `validate` refuses this; the check is also what a composition root reads before open.
    [[nodiscard]] bool unbounded() const noexcept {
        return cpu_pinned_bytes == 0 && cpu_arena_bytes == 0 && gpu_bytes == 0 &&
               vendor_bytes == 0 && max_leases == 0;
    }
};

// Why a reservation (or a budget declaration) was refused. `BudgetExceeded` is the steady-state
// answer a producer applies its drop policy to; `InvalidAmount` is a caller bug (a zero-byte
// reservation, or a release larger than live); `UndeclaredBudget` is the one `validate` returns
// for the all-zero record.
enum class HeavyBudgetErrorKind : std::uint8_t {
    BudgetExceeded,
    InvalidAmount,
    UndeclaredBudget,
};

[[nodiscard]] constexpr std::string_view
heavy_budget_error_kind_name(HeavyBudgetErrorKind kind) noexcept {
    switch (kind) {
    case HeavyBudgetErrorKind::BudgetExceeded:
        return "budget_exceeded";
    case HeavyBudgetErrorKind::InvalidAmount:
        return "invalid_amount";
    case HeavyBudgetErrorKind::UndeclaredBudget:
        return "undeclared_budget";
    }
    return "unknown";
}

// One refusal, as a value. `requested` is the amount the caller asked to reserve (0 for a
// declaration refusal); `live` is what the field held when the refusal happened; `limit` is the
// field's cap (0 for an unbudgeted field, which cannot be a `BudgetExceeded`). Names and sizes
// only - never payload (spec section 8).
struct HeavyBudgetError {
    HeavyBudgetErrorKind kind = HeavyBudgetErrorKind::BudgetExceeded;
    HeavyBudgetField field = HeavyBudgetField::CpuArenaBytes;
    std::uint64_t requested = 0;
    std::uint64_t live = 0;
    std::uint64_t limit = 0;

    [[nodiscard]] friend bool operator==(const HeavyBudgetError&,
                                         const HeavyBudgetError&) = default;
};

// `validate`'s answer for a budget declaration: ok, or the `UndeclaredBudget` error value.
// There is no per-field error today because 0 is a legal "not budgeted" spelling for any single
// field; the only invalid declaration is the empty one.
[[nodiscard]] inline std::expected<void, HeavyBudgetError> validate(const HeavyBudget& budget) {
    if (budget.unbounded()) {
        return std::unexpected(HeavyBudgetError{HeavyBudgetErrorKind::UndeclaredBudget,
                                                HeavyBudgetField::CpuArenaBytes, 0, 0, 0});
    }
    return {};
}

// The section 5 counters, as one snapshot. `live`/`peak` are indexed by
// `HeavyBudgetField` (byte fields in bytes, `Leases` in slots). `peak_bytes` is the largest
// single-field live figure since open, which is what makes a transient spike visible (the
// `MemoryCategoryStats` reasoning, spec section 5). `copies_per_frame` and `upload_bytes` are
// plain counters the stage adds to (spec section 5: a counted copy is a tuning signal, a silent
// one a contract breach); this slice records them, it does not detect the copies.
struct HeavyCounters {
    std::uint64_t live[kHeavyBudgetFieldCount] = {};
    std::uint64_t peak[kHeavyBudgetFieldCount] = {};
    std::uint64_t peak_bytes = 0;
    std::uint64_t outstanding_leases = 0;
    std::uint64_t allocations_rejected = 0;
    std::uint64_t copies_per_frame = 0;
    std::uint64_t upload_bytes = 0;

    [[nodiscard]] std::uint64_t live_bytes(HeavyBudgetField field) const noexcept {
        return live[static_cast<std::size_t>(field)];
    }
    [[nodiscard]] std::uint64_t peak_for(HeavyBudgetField field) const noexcept {
        return peak[static_cast<std::size_t>(field)];
    }
};

// The accounting half of a heavy service: one declared budget, thread-safe reservation, and the
// section 5 counters. Reserve before allocating; release when the memory (or the lease) returns.
//
// Vendor bytes (spec section 4.2) are self-reported through the same `reserve`/`release` calls:
// the framework cannot see inside a vendor allocator, so the stage reports at its allocation
// points and the budget check treats an unreported byte as uncharged. That is the honest seam
// the spec names; there is deliberately no watchdog timer here - a stage that stops reporting
// under-reports, and the counter is how that shows up, not a timer this type owns.
class HeavyBudgetTracker {
public:
    explicit HeavyBudgetTracker(HeavyBudget budget = {});

    HeavyBudgetTracker(const HeavyBudgetTracker&) = delete;
    HeavyBudgetTracker& operator=(const HeavyBudgetTracker&) = delete;

    // Charges `bytes` (1 = one slot, for `Leases`) against `field`. On success the live figure
    // and peak move; on refusal nothing moves except `allocations_rejected` and `last_refusal()`.
    // A zero-byte reservation is `InvalidAmount`: reserving nothing is a caller bug, and letting
    // it pass would hide a size-0 allocation the caller thinks it accounted for. Never blocks,
    // never allocates.
    [[nodiscard]] std::expected<void, HeavyBudgetError> reserve(HeavyBudgetField field,
                                                                std::uint64_t bytes);

    // Returns a reservation. Releasing more than the field holds is `InvalidAmount` and releases
    // nothing: an over-release is a double-return bug, and silently clamping it to zero would
    // hide exactly the leak-accounting error this type exists to catch. Never blocks, never
    // allocates.
    [[nodiscard]] std::expected<void, HeavyBudgetError> release(HeavyBudgetField field,
                                                                std::uint64_t bytes);

    // The stage's own conversion-copy and CPU-fallback-upload accounting (spec section 5).
    // Counters only: the stage calls these at the copy/transfer points it owns.
    void note_copies(std::uint64_t copies) noexcept {
        copies_per_frame_.fetch_add(copies, std::memory_order_relaxed);
    }
    void note_upload_bytes(std::uint64_t bytes) noexcept {
        upload_bytes_.fetch_add(bytes, std::memory_order_relaxed);
    }

    [[nodiscard]] std::uint64_t live(HeavyBudgetField field) const noexcept {
        return live_[static_cast<std::size_t>(field)].load(std::memory_order_acquire);
    }
    [[nodiscard]] std::uint64_t peak(HeavyBudgetField field) const noexcept {
        return peak_[static_cast<std::size_t>(field)].load(std::memory_order_acquire);
    }
    // A snapshot of the declared budget (each field read atomically; see `set_budget`).
    [[nodiscard]] HeavyBudget budget() const noexcept {
        HeavyBudget snapshot;
        snapshot.cpu_pinned_bytes = budget_cpu_pinned_.load(std::memory_order_acquire);
        snapshot.cpu_arena_bytes = budget_cpu_arena_.load(std::memory_order_acquire);
        snapshot.gpu_bytes = budget_gpu_.load(std::memory_order_acquire);
        snapshot.vendor_bytes = budget_vendor_.load(std::memory_order_acquire);
        snapshot.max_leases = budget_max_leases_.load(std::memory_order_acquire);
        return snapshot;
    }
    // Replaces the declared budget (the pressure host's shrink-on-return rung lowers a cap; see
    // `capture_pressure_host.hpp`). A cap may not go below what is currently live in that field:
    // the new budget is refused as a value rather than installed, because a cap below live would
    // make the next release look like an over-release. Fields left at 0 accept any live figure
    // (unbudgeted, reserve always succeeds - the `reserve` rule). Callers shrinking a cap floor
    // the target at the field's current `live(field)` first (the host's `shrink_arena_to` does
    // exactly this); there is deliberately no raise-to-live-then-lower dance, which would race
    // a concurrent reserve between the two calls. The cap is held in an atomic so a concurrent
    // `reserve` on another thread reads a whole budget: one field can still race a multi-field
    // replacement, which is the checkpoint-sampling rule `snapshot()` states - budget
    // replacement is composition-root work, not a hot path.
    [[nodiscard]] std::expected<void, HeavyBudgetError> set_budget(const HeavyBudget& next);
    [[nodiscard]] bool budgeted(HeavyBudgetField field) const noexcept {
        return budget_limit_load(field) != 0;
    }
    // The most recent refusal, or a zeroed `BudgetExceeded` record before the first. Written by
    // whichever thread was refused; reads are racy by design (a diagnostic, not a control path),
    // so the fields are read under no lock and a torn read only ever shows a stale refusal.
    [[nodiscard]] HeavyBudgetError last_refusal() const noexcept;

    // One snapshot of every counter. Each field is read atomically; together they are a
    // checkpoint sample (spec section 5: sampled at checkpoints, not per frame), not a
    // consistent cut across fields.
    [[nodiscard]] HeavyCounters snapshot() const noexcept;

    // The optional refusal hook (see the header): invoked on the refusing thread after the
    // counters and `last_refusal()` are updated, only for a `BudgetExceeded` refusal. A plain
    // fn ptr + context, never `std::function` on this path: `reserve` is called from producer
    // threads and must stay allocation-free and wait-free. The hook runs synchronously on the
    // caller's thread, so it must never touch UI state - the detector's hook only stages atomics
    // and posts to its completion queue, the `ObservablePublisher` producer rule. Borrowed: the
    // context must outlive the tracker (or the hook must be cleared with `set_refusal_hook`
    // before the owner dies, the composition root's stop order). Passing a null fn clears it.
    using RefusalHook = void (*)(void* context, const HeavyBudgetError& error) noexcept;
    void set_refusal_hook(RefusalHook hook, void* context) noexcept {
        refusal_hook_context_.store(context, std::memory_order_release);
        refusal_hook_.store(hook, std::memory_order_release);
    }
    [[nodiscard]] RefusalHook refusal_hook() const noexcept {
        return refusal_hook_.load(std::memory_order_acquire);
    }

    // One successful reserve/release movement, as the retention hook sees it. `amount` is the
    // reservation that just moved; `live_after` is the field's live figure immediately after the
    // movement (this thread's own CAS result, so exact even under contention); `kind` says which
    // direction. Names and sizes only - never payload (spec section 8).
    enum class RetentionKind : std::uint8_t {
        Reserved,
        Released,
    };
    struct RetentionEvent {
        RetentionKind kind = RetentionKind::Reserved;
        HeavyBudgetField field = HeavyBudgetField::CpuArenaBytes;
        std::uint64_t amount = 0;
        std::uint64_t live_after = 0;

        [[nodiscard]] friend bool operator==(const RetentionEvent&,
                                             const RetentionEvent&) = default;
    };

    [[nodiscard]] static constexpr std::string_view
    retention_kind_name(RetentionKind kind) noexcept {
        switch (kind) {
        case RetentionKind::Reserved:
            return "reserved";
        case RetentionKind::Released:
            return "released";
        }
        return "unknown";
    }

    // The optional retention hook (see the header): invoked on the reserving/releasing thread
    // after a successful `reserve`/`release` moves the counters, never on a refusal or an
    // `InvalidAmount`. A plain fn ptr + context, never `std::function` on this path: the hook runs
    // synchronously on the caller's (possibly producer) thread, so it must never block, touch UI
    // state, or format a log line - it stages ids/sizes for a UI-thread consumer, the
    // `ObservablePublisher` producer rule. Borrowed: the context must outlive the tracker (or the
    // hook must be cleared with `set_retention_hook` before the owner dies, the composition
    // root's stop order). Passing a null fn clears it. With no hook registered the steady path
    // stays allocation-free (one atomic load per movement).
    using RetentionHook = void (*)(void* context, const RetentionEvent& event) noexcept;
    void set_retention_hook(RetentionHook hook, void* context) noexcept {
        retention_hook_context_.store(context, std::memory_order_release);
        retention_hook_.store(hook, std::memory_order_release);
    }
    [[nodiscard]] RetentionHook retention_hook() const noexcept {
        return retention_hook_.load(std::memory_order_acquire);
    }

private:
    // Invokes the refusal hook for a `BudgetExceeded` refusal. Called from `reserve` after the
    // refusal record is stored; the hook load is one acquire, so an unset hook costs one atomic
    // load and the tracker stays allocation-free either way.
    void notify_refusal(const HeavyBudgetError& error) noexcept {
        if (const RefusalHook hook = refusal_hook()) {
            hook(refusal_hook_context_.load(std::memory_order_acquire), error);
        }
    }
    // Invokes the retention hook for one successful movement. Called from `reserve`/`release`
    // after the CAS installed the new live figure (and after the peak update on the reserve path,
    // so a hook that reads `snapshot()` sees the movement complete); the hook load is one acquire,
    // so an unset hook still costs no allocation.
    void notify_retention(const RetentionEvent& event) noexcept {
        if (const RetentionHook hook = retention_hook()) {
            hook(retention_hook_context_.load(std::memory_order_acquire), event);
        }
    }
    // The declared budget, one atomic per field so `reserve` on a producer thread and
    // `set_budget` on the composition root never race on a plain struct. Seeded from the ctor's
    // budget; replaced field-by-field by `set_budget`.
    [[nodiscard]] std::uint64_t budget_limit_load(HeavyBudgetField field) const noexcept {
        switch (field) {
        case HeavyBudgetField::CpuPinnedBytes:
            return budget_cpu_pinned_.load(std::memory_order_acquire);
        case HeavyBudgetField::CpuArenaBytes:
            return budget_cpu_arena_.load(std::memory_order_acquire);
        case HeavyBudgetField::GpuBytes:
            return budget_gpu_.load(std::memory_order_acquire);
        case HeavyBudgetField::VendorBytes:
            return budget_vendor_.load(std::memory_order_acquire);
        case HeavyBudgetField::Leases:
            return budget_max_leases_.load(std::memory_order_acquire);
        }
        return 0;
    }
    void budget_limit_store(HeavyBudgetField field, std::uint64_t value) noexcept {
        switch (field) {
        case HeavyBudgetField::CpuPinnedBytes:
            budget_cpu_pinned_.store(value, std::memory_order_release);
            break;
        case HeavyBudgetField::CpuArenaBytes:
            budget_cpu_arena_.store(value, std::memory_order_release);
            break;
        case HeavyBudgetField::GpuBytes:
            budget_gpu_.store(value, std::memory_order_release);
            break;
        case HeavyBudgetField::VendorBytes:
            budget_vendor_.store(value, std::memory_order_release);
            break;
        case HeavyBudgetField::Leases:
            budget_max_leases_.store(value, std::memory_order_release);
            break;
        }
    }

    std::atomic<std::uint64_t> budget_cpu_pinned_{0};
    std::atomic<std::uint64_t> budget_cpu_arena_{0};
    std::atomic<std::uint64_t> budget_gpu_{0};
    std::atomic<std::uint64_t> budget_vendor_{0};
    std::atomic<std::uint64_t> budget_max_leases_{0};
    std::atomic<std::uint64_t> live_[kHeavyBudgetFieldCount]{};
    std::atomic<std::uint64_t> peak_[kHeavyBudgetFieldCount]{};
    std::atomic<std::uint64_t> rejected_{0};
    std::atomic<std::uint64_t> copies_per_frame_{0};
    std::atomic<std::uint64_t> upload_bytes_{0};
    // The last refusal, packed for lock-free reads: kind/field in the low byte pair, then
    // requested, live and limit. `last_refusal()` unpacks; a reader racing the writer may see a
    // newer requested with an older live, which is acceptable for a diagnostic (see above).
    mutable std::atomic<std::uint64_t> refusal_meta_{0};
    mutable std::atomic<std::uint64_t> refusal_requested_{0};
    mutable std::atomic<std::uint64_t> refusal_live_{0};
    mutable std::atomic<std::uint64_t> refusal_limit_{0};
    // The optional refusal hook (see `set_refusal_hook`). Two atomics so a producer thread and
    // the composition root never race on a plain pair; the hook itself is stored second and
    // released last, so a reader that sees a hook also sees its context.
    mutable std::atomic<void*> refusal_hook_context_{nullptr};
    mutable std::atomic<RefusalHook> refusal_hook_{nullptr};
    // The optional retention hook (see `set_retention_hook`): the same two-atomics shape as the
    // refusal hook, stored context-first so a reader that sees a hook also sees its context.
    mutable std::atomic<void*> retention_hook_context_{nullptr};
    mutable std::atomic<RetentionHook> retention_hook_{nullptr};
};

} // namespace tessera::appfw
