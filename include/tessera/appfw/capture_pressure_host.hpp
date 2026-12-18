// SPDX-License-Identifier: MIT
//
// `capture_pressure_host`: the composition-root glue between a `CapturePipelineService`, its
// `FramePool` and a `PressureRegistry` (docs/specs/heavy-memory-v1.md section 7; the S2
// reference consumer of the Stage 1 budget/pressure types).
//
//   PressureRegistry ──(sink)──▶ CapturePressureHost ──▶ CapturePipelineService
//                                    │  owns                 │ step_once()
//                                    │  a budget tracker     └─ on_frame (via the pool lease)
//
// Ownership: the host owns a `HeavyBudgetTracker` (`cpu_arena_bytes` + `max_leases`) - or adopts
// the caller's tracker, see `adopt_tracker` - the pool (an RAII wrapper is deliberately avoided -
// `FramePool` is not movable, so the host holds the caller's pool by pointer and the caller keeps
// the pool object alive for the host's life, the same borrowed shape the pipeline service itself
// uses) and one `PressureRegistration`. The host must outlive the pipeline service; the service
// must outlive the host's step, because `step_once()` drives it.
//
// Budget wiring: the pipeline's own pool-lease acquisitions charge the tracker (`reserve` on
// acquire, `release` on return - both in the pipeline's step, mirroring the pool's slot
// accounting) through the `HeavyBudgetTracker*` its ctor took. The tracker the pipeline charges
// is the one the host reads through (`tracker()`), which at the composition root is either the
// host's own or an adopted external one - the two must be the same object, or `adopt_tracker`
// refuses. With no tracker attached the pipeline behaves exactly as before this slice (the
// pool's slot bound is the only limit), which is the compat contract the capture suite pins.
//
// Pressure answer (spec section 7 rule 3, the rungs this slice implements):
//   * `Advisory` - trim: nothing to trim beyond idle slots, so the host asks the pipeline to
//     drop queued frames (DropOldest) and releases their budget. In-flight leases (the frame
//     being processed) are never touched: the drop list is the ring only.
//   * `High` - trim plus shrink-on-return: the host records a shrink target; leases returning
//     from then on are expected to come back below it, and the host reports the shrink as the
//     ring drains. There is no pool resize API in this slice (the pool is fixed at open), so
//     "shrink" here is the accounting half: the budget cap comes down to the target, and the
//     pool's own capacity bound is reported in the diagnostic.
//   * `Critical` - degrade: the host stops stepping the pipeline (the stage-degrade rung, spec
//     rule 3 rung 3, in its CPU-reference form: a stopped pipeline produces no frames and holds
//     no new leases). The registry's automatic recovery calls the sink's `resume` callback once
//     the detector leaves the pause zone; the app's explicit `resume()` remains the override.
//
// The host is UI-thread state, like the registry it registers with. Producer threads report
// through the tracker's atomics; `step_once` and `relieve` run on the owning thread.

#pragma once

#include "tessera/appfw/heavy_budget.hpp"
#include "tessera/appfw/memory_admission.hpp"
#include "tessera/appfw/pressure_registry.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace tessera::appfw {

class CapturePipelineService;
class FramePool;

namespace detail {
class CapturePressureHostImpl;
} // namespace detail

// The S2 reference consumer of Stage 1's budget accounting and pressure registry. Constructed by
// the composition root with the pipeline service and its pool, then `attach`ed to the registry
// at the service's `start()` and detached at `stop()` (the registration's lifetime is the
// service's).
class CapturePressureHost {
public:
    // `pipeline` and `pool` are borrowed and must outlive the host. `budget` is the declared
    // HeavyBudget for this pipeline (validated here: an all-zero budget is refused, because a
    // pressure host with no budget to enforce is a silent no-op - the spec's "undeclared" case).
    // The budget this host charges is `cpu_arena_bytes` (pool slot bytes) and `max_leases`
    // (pool slots); fields the budget sets beyond those are honoured by the tracker but the
    // pipeline charges only those two.
    // Construction order at the composition root: the pipeline is built with this host's tracker
    // pointer (pass `host.tracker()` as the pipeline's `budget_tracker` ctor argument), or the
    // host is built first around a pipeline that was itself built with a tracker the host then
    // adopts. The first form is the tested one; see `tracker()`.
    CapturePressureHost(CapturePipelineService& pipeline, FramePool& pool, HeavyBudget budget);

    CapturePressureHost(const CapturePressureHost&) = delete;
    CapturePressureHost& operator=(const CapturePressureHost&) = delete;

    ~CapturePressureHost();

    // --- pressure registration -----------------------------------------------------------------

    // Registers this host's sink with `registry`. Idempotent while attached; detaches from any
    // previous registry first. Returns false when the registry refused (full or invalid sink):
    // the host is then unregistered and its `relieve` path is purely the explicit calls below.
    bool attach(PressureRegistry& registry);
    // Removes the sink (its `PressureRegistration` dies with the host or here, whichever comes
    // first).
    void detach() noexcept;

    // --- explicit pressure (the host's degradation authority) -----------------------------------

    // Drops every queued frame in the pipeline's ring, releasing each one's budget. Returns the
    // bytes freed. Never touches the frame being processed: queued leases only.
    [[nodiscard]] std::uint64_t trim_queued() noexcept;
    // Records `target` as the shrink-on-return byte level for `cpu_arena_bytes`: the tracker
    // cap comes down to `target` (never below what is currently live - a shrink cannot evict an
    // outstanding lease, spec section 7 rule 4), so subsequent reservations refuse at the lower
    // cap and the pool drains toward it as leases return. Returns the cap now in force.
    [[nodiscard]] std::uint64_t shrink_arena_to(std::uint64_t target) noexcept;
    // Degrades: stops stepping the pipeline. Idempotent. Automatic recovery uses the registry's
    // sink `resume` callback; `resume()` is the app's explicit override (it also marks the
    // registration Active so no automatic offer follows).
    void degrade() noexcept;
    void resume() noexcept;
    [[nodiscard]] bool degraded() const noexcept;

    // One pipeline step if not degraded; 0 frames processed while degraded (the pipeline is
    // not driven, so no new leases are taken and queued ones stay queued until `trim_queued`
    // or `resume`).
    std::size_t step_once();

    // --- budget queries -------------------------------------------------------------------------

    // The tracker this host owns. At the composition root the construction order is: host's
    // tracker first, then the pipeline built with `&host.tracker()` as its `budget_tracker`
    // argument, then the host itself (which takes the pipeline by reference). In practice the
    // root declares a `HeavyBudgetTracker` with the host's budget, builds the pipeline with its
    // pointer, builds the host around that same tracker budget, and the two trackers must agree
    // - the host's `set_budget`/`shrink` writes go to ITS tracker, so the root must hand the
    // pipeline the host's tracker. The slice's tests do this by building the pipeline first
    // with a standalone tracker and adopting it via `adopt_tracker` (below) before any step.
    [[nodiscard]] HeavyBudgetTracker& tracker() noexcept;
    [[nodiscard]] const HeavyBudgetTracker& tracker() const noexcept;
    // Adopts an externally-owned tracker (the pipeline's `budget_tracker`): replaces the host's
    // owned tracker contents with a copy-in of `adopted`'s budget and repoints future accounting
    // at `adopted`. Call before the first step. Returns false when the pipeline already charged
    // a different tracker (counters non-zero) - adopting then would double-count.
    bool adopt_tracker(HeavyBudgetTracker& adopted) noexcept;

    [[nodiscard]] HeavyCounters counters() const noexcept;
    // The live `cpu_arena_bytes` figure (pool slot bytes currently charged).
    [[nodiscard]] std::uint64_t live_arena_bytes() const noexcept;
    // The three-class declaration this host's pool sizing honestly implies (heavy-memory-v1
    // section 4.4), for the composition root to register with `ResourceAdmission`: the pool's
    // slots are the working set — `essential` is one slot (a pipeline that cannot hold a single
    // frame in flight is not operational), `reclaimable` is the remaining slots (idle slots and
    // queued frames are exactly what the trim rung releases), and `transient` is the staging
    // scratch `step_once` sizes to the largest frame (released when the step ends; never held
    // resident). The tracker caps ride along (`cpu_arena_bytes` = pool capacity, `max_leases`
    // = slots) so a tracker built from this declaration (`ResourceAdmission::make_tracker`)
    // matches the budget this host was constructed with. Registration allocates nothing
    // proportional to these figures — they are numbers in one admission slot.
    [[nodiscard]] MemoryDeclaration memory_declaration() const noexcept;
    // The most recent refusal this host's tracker recorded (the diagnostic mirror of
    // `HeavyBudgetTracker::last_refusal`).
    [[nodiscard]] HeavyBudgetError last_refusal() const noexcept;

private:
    friend class detail::CapturePressureHostImpl;

    // The sink callbacks, declared here so the `.cpp` keeps the impl pimpl's layout private.
    [[nodiscard]] std::uint64_t sink_live_bytes() const noexcept;
    [[nodiscard]] std::uint64_t sink_relieve(ReclaimRung rung) noexcept;
    [[nodiscard]] bool sink_resume(ReclaimRung previous) noexcept;

    HeavyBudget budget_;
    std::unique_ptr<detail::CapturePressureHostImpl> impl_;
};

} // namespace tessera::appfw
