// SPDX-License-Identifier: MIT
//
// `PressureDetector`: the framework-side automatic OOM/pressure detection for developer heavy
// services (docs/specs/heavy-memory-v1.md sections 4.3 and 7). The `PressureRegistry` answers a
// level; until this type, deciding *when* to ask was composition-root policy written by hand in
// every service. The detector owns that decision: it observes the signals the framework already
// produces, escalates a level under one rule with a cooldown, and asks the registry to relieve
// at the new level - largest-first, as the registry already orders it.
//
// Inputs (value signals plus host-checkpoint GPU state; no per-frame polling):
//
//   1. OS hint: `on_os_hint()` - called from the window/OS event path when a
//      `hal::WindowEventType::MemoryPressure` event arrives (the `Application` lifecycle sink
//      adapter forwards it here). The event carries its platform-mapped `MemoryPressureLevel`
//      (os-events-v1.md section 2.5), which maps directly to `PressureLevel`; a source that
//      cannot tell reports Advisory, which is also the default argument.
//   2. Budget refusals: the detector registers its hook on a `HeavyBudgetTracker`
//      (`observe_tracker`), and a `BudgetExceeded` refusal - and only that refusal - notifies
//      it. `InvalidAmount` is a caller bug and never escalates.
//   3. Allocation failure: `note_allocation_failure()`, for appfw-layer heavy paths and for the
//      host-forwarded RHI seam (issue #1790): a framework cache records a terminal failure on
//      `rhi::Device` after its evict-and-retry-once fails (`Device::report_allocation_failure`),
//      the host drains it with `take_allocation_failure()` and forwards the layer-0 value through
//      `app::LifecycleSink::on_gpu_allocation_failure` to this note. Rendering names no appfw type.
//   4. GPU memory (issues #1790): `note_gpu_memory(DeviceMemoryStats)` (a host checkpoint sample)
//      plus `observe_admission(ResourceAdmission&)` feed the GPU threshold: live GpuBytes across
//      admitted services + RHI device live bytes vs. the configured GPU envelope. Driver heap
//      budgets are corroboration only: a driver figure below the declared envelope lowers the
//      effective ceiling but never escalates on its own.
//
// Escalation table (spec section 7 rule 2: advisory = OS/heap shrinking or a soft threshold,
// high = a refusal occurred, critical = the device cannot continue allocating):
//
//   signal                                        escalates to   source in the spec
//   -------------------------------------------   ------------   ------------------
//   OS memory-pressure hint (its level)           direct         rule 2; os-events-v1 section 2.5
//     Advisory -> Advisory, High -> High, Critical -> Critical
//   single `BudgetExceeded` refusal               High           rule 2, high clause ("a refusal
//                                                                occurred") - spec section 7
//                                                                names a refusal High, so the
//                                                                first refusal is NOT Advisory
//   repeated refusals (refusals_to_critical       Critical       rule 2, critical clause: after
//     within the window) or a refusal while       the configured count, the service is
//     already at High                             effectively out of budget
//   allocation-failure note                       Critical       rule 2, critical clause
//   GPU threshold over the effective ceiling      High           declared_budget, or
//                                                                driver_budget_shrink when the
//                                                                driver lowered the ceiling
//   live bytes at/above the soft ceiling          (no escalation; see de-escalation - the
//                                                  ceiling gates stepping down, not up)
//
// Detector state machine (spec section 7; the hysteresis rule). The committed state is one of
// Normal / Advisory / High / Critical (`level()`'s nullopt is Normal). Transitions, all counted
// with one diagnostic each (names/sizes/level only):
//
//   state        signal applied in tick()                    next state
//   -----------  ------------------------------------------  -------------------------------
//   Normal       OS hint (level)                             -> the hint's PressureLevel
//   Normal       single refusal                              -> High
//   any          repeated refusals / alloc failure           -> Critical (cooldown-respecting)
//   Advisory     refusal                                     -> High
//   High         repeated refusals                           -> Critical
//   any elevated quiet + headroom rule met (below)          -> one rung down (per interval)
//
// The detector never invents a level above what a signal said, and never steps down on a signal:
// de-escalation only lowers, only on the quiet rule.
//
// HYSTERESIS RECOVERY (the no-bounce rule): return toward Normal ONLY when BOTH hold for a
// continuous `deescalation_quiet_seconds` on the injected clock: (a) pressure signals absent —
// no OS hint, no refusal, no allocation failure staged or applied in the interval — AND (b)
// framework headroom suffices — total live bytes (essential + reclaimable live across the
// registry) at or below `normal_ceiling_live_bytes` (0 = no byte gate, quiet alone decides).
// A successful allocation immediately after a relieve does NOT bounce the state back: the quiet
// interval still has to run. De-escalation steps down ONE rung per full quiet interval (the
// conservative reading: a Critical that collapses straight to Normal on one quiet tick would
// re-escalate just as fast on the next frame burst); each step re-arms the quiet clock. Every
// transition increments `transitions()` and writes the pressure diagnostic.
//
// A refusal storm produces one `relieve` per level-step, not one per refusal: after an
// escalation, further escalations wait `cooldown_seconds` on the injected clock (and a refusal
// inside the cooldown still counts toward the critical window). Escalations ask the registry
// with the ask-everyone wrapper today; the bounded `relieve(level, needed_bytes)` form is the
// admission manager's stop-at-sufficient path (spec section 7) for a host that computes an
// episode need — the detector passes no need figure because its signals carry none.
//
// Thresholds, honestly: the detector sees one aggregate - `PressureRegistry::total_live_bytes()`
// - refusal counts, and the GPU inputs above. It does not see per-service CPU budgets, so the
// soft CPU ceiling is an absolute byte figure the composition root configures (0 = disabled: the
// refusal IS the hard signal and the soft figure corroborates standing down). The GPU threshold
// keys on the declared envelope and admitted live GpuBytes plus the RHI DeviceMemoryStats live
// figure, with driver heap budgets as corroboration only; escalations name their source
// (`alloc_failure`, `declared_budget`, `driver_budget_shrink`; plus `os_hint`/`budget_refusal`).
//
// Diagnostics (spec section 4.3, ADR-022): on each escalation the detector increments the
// `heavy.pressure.escalations` counter and writes ONE structured log line (code
// `TESSERA_HEAVY_PRESSURE`) through the borrowed `diagnostics::Logger` - names and sizes only,
// never payload (spec section 8). Refusals that the cooldown suppresses still count in the
// detector's own counters and in the tracker's `allocations_rejected`; they do not each write
// a log line. Either collaborator may be null (headless/service tests): the counters still move
// and escalations still relieve. The logger/metrics live in `tessera_diagnostics`, which
// `tessera_appfw_core` links PRIVATE (the composition root that wants the published line links
// the diagnostics library itself, as the app driver already does for its offscreen reporter).
//
// Threading (loud, because `relieve` runs sink callbacks that touch service state):
//
//   * UI thread: owns the level, the cooldown/window bookkeeping and every `relieve` call.
//   * Any producer thread: `note_refusal` (the tracker hook), `note_allocation_failure` and
//     `on_os_hint` may be called from anywhere. With a queue attached they stage one coalesced
//     completion (`post-once`, the `ObservablePublisher` shape) and return; they never relieve
//     inline. Without a queue (`direct` mode, for headless tests and single-threaded drivers)
//     the caller promises UI-thread calls, and the relieve runs inline on that thread - the
//     same contract `ObservablePublisher::drain` states for its owner. Mixing a producer call
//     into direct mode is a contract violation the caller can see in review, not a race this
//     type can detect.
//   * `tick()` runs on the UI thread (from the completion drain, or the owner's frame tick):
//     it applies staged signals in arrival order, then evaluates the GPU threshold and
//     de-escalation. `note_gpu_memory`/`observe_admission` are UI-thread checkpoint calls.
//
// Reading the level from a producer thread is safe: `level()` is a relaxed atomic load of the
// last level the UI thread committed. The TSX cells (`level`, `live_bytes`) are set on the UI
// thread in `apply`/`tick`, like every other observable write (compute-dataflow section 6.2).
//
// Ownership: the composition root constructs the detector around the registry it also built,
// borrows it to trackers (`observe_tracker`), to `Application` (`set_pressure_detector`), and
// to services that register sinks. It must outlive all of them or be unobserved first
// (`unobserve_tracker` before a tracker dies; the detector unobserves on its own destruction
// only for trackers it still holds - see `observe_tracker`'s lifetime rule).

#pragma once

#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/pressure_registry.hpp"
#include "tessera/hal/memory_pressure.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

namespace tessera::diagnostics {
class Logger;
class MetricsRegistry;
} // namespace tessera::diagnostics

namespace tessera::ui {
class UpdateScheduler;
} // namespace tessera::ui

namespace tessera::rendering::rhi {
struct DeviceMemoryStats;
} // namespace tessera::rendering::rhi

namespace tessera::appfw {

class PressureDetector;
class ResourceAdmission;

// The escalation policy, explicit: every number a host would otherwise hand-tune in a service
// is a field here with a desktop-sane default, so two services cannot drift into two policies.
struct PressureDetectorConfig {
    // Minimum seconds between two escalations, on the injected clock. A refusal storm inside
    // the cooldown still counts toward `refusals_to_critical`; it just does not relieve again.
    double cooldown_seconds = 5.0;
    // `BudgetExceeded` refusals inside the window (staged signals the UI thread has applied,
    // plus the ones the cooldown suppressed, counted at apply time) that escalate High ->
    // Critical. 3 refusals is "the service keeps hitting its cap after we asked it to trim".
    std::uint32_t refusals_to_critical = 3;
    // Continuous seconds with signals absent (no hint/refusal/alloc-failure) AND headroom
    // sufficient before `tick()` steps the level down one rung (the hysteresis rule in the
    // header). 15 s is long enough that a bursty producer does not oscillate the ladder, short
    // enough that a recovered service is not degraded for a minute.
    double deescalation_quiet_seconds = 15.0;
    // The headroom gate of the hysteresis rule: de-escalation is blocked while total live bytes
    // (`PressureRegistry::total_live_bytes()`, i.e. live essential + live reclaimable + live
    // transient summed over sinks) exceed this ceiling. 0 disables the byte gate (quiet alone
    // decides). Corroboration, not a trigger: no signal escalates on it. (`soft_ceiling_*` was
    // this field's slice-1 name; `normal_ceiling_*` is the hysteresis reading of the same gate.)
    std::uint64_t normal_ceiling_live_bytes = 0;
    std::uint64_t soft_ceiling_live_bytes = 0;
    // Automatic resume backoff (ADR-138 section 9.1). 0 selects the quiet interval
    // (`deescalation_quiet_seconds`) for the retry delay and flap window, and 8x that delay for
    // the cap; positive values override. The delay doubles on every failed resume or flap.
    double resume_backoff_seconds = 0.0;
    double resume_backoff_max_seconds = 0.0;
    double resume_flap_window_seconds = 0.0;
    // GPU memory threshold (heavy-memory-v1 section 7, issue #1790). `gpu_envelope_bytes` is the
    // configured declared GPU envelope; 0 disables the GPU threshold. The detector compares the
    // admitted services' live GpuBytes plus the latest RHI DeviceMemoryStats::allocation_bytes to
    // the effective High ceiling, which starts at `gpu_high_ceiling_bytes` (0 = the envelope). A
    // driver-reported HeapBudgets figure below the declared envelope lowers that ceiling to the
    // driver figure (corroboration only: it never escalates on driver data alone).
    std::uint64_t gpu_envelope_bytes = 0;
    std::uint64_t gpu_high_ceiling_bytes = 0;
    // Where the coalesced escalation completion is posted. Visible, matching the service-stop
    // cadence the publisher pattern uses.
    runtime::CompletionPriority priority = runtime::CompletionPriority::Visible;
};

// Why an escalation happened, for the one diagnostic line and the counters. Names, never payload.
// The source names are the issue #1790 diagnostic vocabulary: alloc_failure, declared_budget and
// driver_budget_shrink (plus the existing os_hint/budget_refusal).
enum class PressureSignal : std::uint8_t {
    OsHint,
    BudgetRefusal,
    AllocationFailure,
    DeclaredBudget,
    DriverBudgetShrink,
};

[[nodiscard]] constexpr std::string_view pressure_signal_name(PressureSignal signal) noexcept {
    switch (signal) {
    case PressureSignal::OsHint:
        return "os_hint";
    case PressureSignal::BudgetRefusal:
        return "budget_refusal";
    case PressureSignal::AllocationFailure:
        return "alloc_failure";
    case PressureSignal::DeclaredBudget:
        return "declared_budget";
    case PressureSignal::DriverBudgetShrink:
        return "driver_budget_shrink";
    }
    return "unknown";
}

// The OS hint's platform-mapped level maps directly to the detector's level (issue #1789); an
// out-of-range value is the safe Advisory default, never an invented escalation.
[[nodiscard]] constexpr PressureLevel
pressure_level_from_hint(hal::MemoryPressureLevel level) noexcept {
    switch (level) {
    case hal::MemoryPressureLevel::Advisory:
        return PressureLevel::Advisory;
    case hal::MemoryPressureLevel::High:
        return PressureLevel::High;
    case hal::MemoryPressureLevel::Critical:
        return PressureLevel::Critical;
    }
    return PressureLevel::Advisory;
}

class PressureDetector {
public:
    // `registry`, `clock` and `scheduler` are borrowed and must outlive the detector.
    // `completions` may be null (direct mode: the caller promises UI-thread signal calls, see
    // the header). `logger`/`metrics` may be null (the diagnostics emission is then counted
    // only). The TSX cells are seeded "none"/0 and move only on the UI thread.
    PressureDetector(PressureRegistry& registry, runtime::Clock& clock,
                     ui::UpdateScheduler& scheduler,
                     runtime::CompletionQueue* completions = nullptr,
                     diagnostics::Logger* logger = nullptr,
                     diagnostics::MetricsRegistry* metrics = nullptr,
                     PressureDetectorConfig config = {});

    PressureDetector(const PressureDetector&) = delete;
    PressureDetector& operator=(const PressureDetector&) = delete;
    ~PressureDetector();

    // --- observation wiring (UI thread, composition root) ---------------------------------------

    // Registers the detector's refusal hook on `tracker`. Borrowed the other way: the tracker
    // stores this detector's fn ptr + context, so the detector must outlive the tracker OR
    // `unobserve_tracker` must run first. The detector's destructor unobserves every tracker it
    // still holds, so the common order (root scope: trackers die first, then the detector) is
    // safe either way; a tracker that outlives the detector must be unobserved explicitly.
    void observe_tracker(HeavyBudgetTracker& tracker) noexcept;
    void unobserve_tracker(HeavyBudgetTracker& tracker) noexcept;

    // --- signals (any thread; see the header's threading contract) -------------------------------

    // The OS hint (`hal::WindowEventType::MemoryPressure` forwarded by the Application sink). Its
    // level maps directly to `PressureLevel`; the default Advisory is the "source cannot tell"
    // value. Any thread; with a queue attached this only stages and posts, never relieves.
    void on_os_hint(hal::MemoryPressureLevel level = hal::MemoryPressureLevel::Advisory) noexcept;

    // One `BudgetExceeded` refusal. Normally reached only through the tracker hook; public so a
    // service with its own budget-like refusal can report it the same way. `InvalidAmount` from
    // a tracker never reaches here (the hook only fires for `BudgetExceeded`).
    void note_refusal() noexcept;

    // A terminal allocation failure: Critical (the device reporting it cannot continue is the
    // spec's critical clause). The appfw layer notes its own paths directly; the RHI seam
    // (`rhi::AllocationFailure`, reported after a cache's evict-and-retry-once fails) reaches this
    // through the host forwarding it. Names/sizes only; this note carries no payload by
    // construction.
    void note_allocation_failure() noexcept;

    // --- GPU memory inputs (UI thread, composition-root/host checkpoints) ------------------------

    // Binds the admission manager whose admitted services' live GpuBytes are summed with the RHI
    // device bytes for the GPU threshold (issue #1790). Borrowed; null detaches. UI thread.
    void observe_admission(ResourceAdmission& admission) noexcept;
    void unobserve_admission() noexcept;

    // Feeds one RHI DeviceMemoryStats sample (a checkpoint, not per frame). Stores the device's
    // allocation_bytes and its device-local HeapBudgets figure; the next tick evaluates the
    // declared-budget threshold against the effective ceiling. Not a staged signal: the sample is
    // state, and the caller may skip frames without changing behaviour.
    void note_gpu_memory(const tessera::rendering::rhi::DeviceMemoryStats& stats) noexcept;

    // Effective GPU ceiling right now (0 when the threshold is disabled): the configured High
    // ceiling, lowered to the latest driver budget only when that budget is below the declared
    // envelope. `gpu_live_bytes` is the figure the threshold compares (admitted services' live
    // GpuBytes plus the last device sample). UI-thread/checkpoint reads.
    [[nodiscard]] std::uint64_t gpu_ceiling_bytes() const noexcept;
    [[nodiscard]] std::uint64_t gpu_live_bytes() const noexcept;

    // --- UI thread
    // --------------------------------------------------------------------------------

    // Applies staged signals (arrival order), evaluates the GPU declared-budget threshold, then
    // evaluates de-escalation. Called by the coalesced completion when a queue is attached, and
    // directly by the owner's tick in direct mode. Allocation-free on the steady path (the
    // diagnostic line allocates once per escalation, which is the section 4.3 emission, not a hot
    // path).
    void tick();

    // --- readout (any thread for the atomics; the cells are UI-thread published) -----------------

    // The level the UI thread last committed. `nullopt` is "none" (no pressure signalled yet);
    // there is no `PressureLevel::None`, so absence is the honest spelling.
    [[nodiscard]] std::optional<PressureLevel> level() const noexcept {
        const std::uint32_t committed = committed_level_.load(std::memory_order_relaxed);
        return committed <= kNoLevel
                   ? std::nullopt
                   : std::optional<PressureLevel>{static_cast<PressureLevel>(committed - 1)};
    }
    [[nodiscard]] const PressureDetectorConfig& config() const noexcept {
        return config_;
    }
    // Staged-but-unapplied signals (producer calls waiting for the UI thread). 0 in direct mode
    // once `tick` has run.
    [[nodiscard]] std::uint64_t pending_signals() const noexcept {
        return staged_.load(std::memory_order_relaxed);
    }
    // Escalations applied (one per `relieve` the detector issued), refusals observed (including
    // cooldown-suppressed ones), and completions actually posted. The deterministic evidence a
    // test or a diagnostics panel reads.
    [[nodiscard]] std::uint64_t escalations() const noexcept {
        return escalations_.load(std::memory_order_relaxed);
    }
    // Automatic recovery outcomes: sinks resumed, resumes refused by re-admission/reload, and
    // offers deferred by backoff.
    [[nodiscard]] std::uint64_t resumes() const noexcept {
        return resumes_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t resume_refusals() const noexcept {
        return resume_refusals_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t resume_deferred() const noexcept {
        return resume_deferred_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t refusals_observed() const noexcept {
        return refusals_observed_.load(std::memory_order_relaxed);
    }
    [[nodiscard]] std::uint64_t completions_posted() const noexcept {
        return completions_posted_.load(std::memory_order_relaxed);
    }
    // Diagnostics lines actually written (0 when no logger is attached).
    [[nodiscard]] std::uint64_t diagnostics_emitted() const noexcept {
        return diagnostics_emitted_.load(std::memory_order_relaxed);
    }
    // Every committed transition (escalation or de-escalation step), counted. The hysteresis
    // evidence a test reads: a flap that bounced would show transitions the quiet rule forbids.
    [[nodiscard]] std::uint64_t transitions() const noexcept {
        return transitions_.load(std::memory_order_relaxed);
    }
    // De-escalation steps applied (the down-half of `transitions()`).
    [[nodiscard]] std::uint64_t deescalations() const noexcept {
        return deescalations_.load(std::memory_order_relaxed);
    }
    // The TSX cells (the `tessera.memory_pressure` builtin manifest registers these two members
    // as the scalar `level`/`live_bytes` observables): `level` is
    // "none"|"advisory"|"high"|"critical", `live_bytes` is the registry total at the last
    // UI-thread evaluation, saturating at INT_MAX for the `int` manifest type. NOTE the manifest
    // contract (services-manifest-v1.md section 2): TSX reads `Observable<T>& name()`, so the
    // manifest's `level` member is this accessor's TSX name - these accessors are the C++ names
    // that name binds to.
    [[nodiscard]] Observable<std::string>& level_cell() noexcept {
        return level_cell_;
    }
    [[nodiscard]] Observable<int>& live_bytes_cell() noexcept {
        return live_bytes_cell_;
    }
    // The TSX verb (`tessera.memory_pressure.relieve(level)`): asks the registry to relieve at
    // the named level now, synchronously on the UI thread, and commits that level as the
    // current one (so a later de-escalation steps down from what TSX asked for). An unknown
    // level string relieves nothing and returns false. This is the explicit act, distinct from
    // the automatic escalations above; it owns no cooldown bookkeeping.
    // CONTRACT: UI thread only (it runs sink callbacks).
    bool relieve_at(std::string_view level_name);

private:
    friend class PressureDetectorTrackerHookAccess;

    static constexpr std::uint32_t kNoLevel = 0;

    // The tracker hook's entry: a plain fn ptr so `reserve` stays allocation-free (see
    // `HeavyBudgetTracker::set_refusal_hook`). Runs on the refusing (producer) thread.
    static void refusal_hook(void* context, const HeavyBudgetError& error) noexcept;

    void stage(PressureSignal signal,
               hal::MemoryPressureLevel level = hal::MemoryPressureLevel::Advisory) noexcept;
    void post_once() noexcept;
    // UI thread: the coalesced completion body.
    void drain_staged() noexcept;
    // UI thread: one escalation step (relieve + counters + diagnostic + cell). Returns true
    // when a relieve was issued.
    bool escalate_to(PressureLevel target, PressureSignal signal, double now_seconds);
    // UI thread: step down one rung when the hysteresis rule (quiet + headroom) is met;
    // publishes the cells. `any_signal` is this tick's staged-signal presence.
    void evaluate_deescalation(double now_seconds, bool any_signal);
    void offer_resume(double now_seconds);
    void publish_cells(std::uint64_t total_live_bytes);
    void emit_diagnostic(PressureSignal signal, PressureLevel level, std::uint64_t released,
                         std::uint64_t total_live, double now_seconds);
    void emit_resume_diagnostic(const PressureResumeResult& result, double now_seconds);
    // GPU threshold helpers (pressure_detector_gpu.cpp): the effective ceiling, the live sum,
    // and whether the threshold is exceeded (with its diagnostic source).
    [[nodiscard]] std::uint64_t effective_gpu_ceiling() const noexcept;
    [[nodiscard]] bool gpu_threshold_exceeded(PressureSignal& source) const noexcept;

    PressureRegistry* registry_ = nullptr;
    runtime::Clock* clock_ = nullptr;
    runtime::CompletionQueue* completions_ = nullptr;
    diagnostics::Logger* logger_ = nullptr;
    diagnostics::MetricsRegistry* metrics_ = nullptr;
    // Borrowed; see `observe_admission`.
    ResourceAdmission* admission_ = nullptr;
    // GPU input state, UI thread (`note_gpu_memory` + `tick`).
    std::uint64_t gpu_device_live_bytes_ = 0;
    std::uint64_t gpu_driver_budget_bytes_ = 0;
    bool gpu_driver_budget_valid_ = false;
    // `MetricsRegistry::kInvalidMetric` (== -1 as size_t), spelled without naming the
    // diagnostics type here: the header forward-declares it so core consumers do not pull the
    // diagnostics headers in. Set in the ctor when a registry is attached.
    std::size_t escalations_metric_ = static_cast<std::size_t>(-1);
    std::size_t resume_refusals_metric_ = static_cast<std::size_t>(-1);
    PressureDetectorConfig config_;

    // Staged signals, producer-written / UI-read. A packed count per signal kind, not a queue:
    // escalation only needs "how many of what arrived since the last apply", and arrival order
    // across kinds does not change the outcome table in the header. Hints are counted per level so
    // one tick applies the strongest staged hint.
    std::atomic<std::uint64_t> staged_os_hints_advisory_{0};
    std::atomic<std::uint64_t> staged_os_hints_high_{0};
    std::atomic<std::uint64_t> staged_os_hints_critical_{0};
    std::atomic<std::uint64_t> staged_refusals_{0};
    std::atomic<std::uint64_t> staged_alloc_failures_{0};
    std::atomic<std::uint64_t> staged_{0};
    // Post-once coalescing flag (the ObservablePublisher shape): at most one completion pending;
    // `drain_staged` clears it only after taking the staged counts, and re-posts if a signal
    // landed during the drain.
    std::atomic<bool> drain_pending_{false};

    std::atomic<std::uint32_t> committed_level_{kNoLevel};
    std::atomic<std::uint64_t> escalations_{0};
    std::atomic<std::uint64_t> refusals_observed_{0};
    std::atomic<std::uint64_t> completions_posted_{0};
    std::atomic<std::uint64_t> diagnostics_emitted_{0};
    std::atomic<std::uint64_t> transitions_{0};
    std::atomic<std::uint64_t> deescalations_{0};
    std::atomic<std::uint64_t> resumes_{0};
    std::atomic<std::uint64_t> resume_refusals_{0};
    std::atomic<std::uint64_t> resume_deferred_{0};

    // Observed trackers, bounded like every other appfw table. UI-thread state (observe /
    // unobserve run on the composition root); the hook itself carries no list access.
    HeavyBudgetTracker* trackers_[8] = {};
    std::size_t tracker_count_ = 0;

    // UI-thread bookkeeping (written and read only in tick/apply).
    std::uint32_t refusals_in_window_ = 0;
    double last_escalation_seconds_ = -1.0;
    double quiet_since_seconds_ = 0.0;
    bool quiet_tracking_ = false;
    bool has_committed_ = false;
    PressureLevel committed_value_ = PressureLevel::Advisory;

    Observable<std::string> level_cell_;
    Observable<int> live_bytes_cell_;
};

} // namespace tessera::appfw
