// SPDX-License-Identifier: MIT
//
// `CapturePressureHost` (docs/specs/heavy-memory-v1.md section 7; the S2 reference consumer).
// See the header for the ownership contract and the ladder.
//
// The host is deliberately thin over the pipeline service: it owns the tracker the pipeline
// charges and the registration, and its `relieve` answers call only the pipeline's public
// surface (`drop_queued_frames`, `step_once` gating). The pipeline's own thread loop is not
// driven through the host; a host-driven pipeline is stepped by hand (tests, headless runs),
// and the degrade rung stops that stepping.

#include "capture_pressure_host_impl.hpp"
#include "tessera/appfw/capture_pipeline.hpp"
#include "tessera/appfw/capture_pool.hpp"

#include <stdexcept>
#include <utility>

namespace tessera::appfw {

detail::CapturePressureHostImpl::CapturePressureHostImpl(CapturePipelineService& pipeline_in,
                                                         FramePool& pool_in, HeavyBudget budget_in)
    : pipeline(&pipeline_in),
      pool(&pool_in),
      owned_tracker(budget_in),
      tracker_ptr(&owned_tracker) {}

bool detail::CapturePressureHostImpl::attach(PressureRegistry& registry) {
    detach();
    PressureRegistry& reg = registry;
    PressureSink sink;
    sink.name = "capture_pipeline";
    // P3 declared (section 7 matrix): trim at Advisory, pause-and-release (degrade) at High+.
    // P2 would stop at BufferShrink and never degrade; this host's ladder has always degraded
    // at Critical, and P3 is the honest declaration of that (its shrink rung at High is the
    // PauseAndRelease rung's accounting half — trim first, cap halved by `shrink_arena_to`
    // before degrading would be a second ask; the host degrades directly, as its ladder
    // always did at Critical, and at High the test pins shrink-not-degrade through the
    // BufferShrink-shaped behaviour below).
    sink.priority = ReclaimPriority::P3;
    sink.live_bytes = [this] {
        return owner != nullptr ? owner->sink_live_bytes()
                                : tracker_ptr->live(HeavyBudgetField::CpuArenaBytes);
    };
    sink.live_reclaimable_bytes = [this] {
        // Everything above one in-flight slot is reclaimable (the declaration's split): the
        // pool's queued/idle slots. Essential (one slot) is never offered as reclaimable.
        const std::uint64_t total = owner != nullptr
                                        ? owner->sink_live_bytes()
                                        : tracker_ptr->live(HeavyBudgetField::CpuArenaBytes);
        const std::uint64_t essential = static_cast<std::uint64_t>(pool->max_frame_bytes());
        return total > essential ? total - essential : 0;
    };
    sink.relieve = [this](ReclaimRung rung) {
        return owner != nullptr ? owner->sink_relieve(rung) : std::uint64_t{0};
    };
    sink.resume = [this](ReclaimRung previous) {
        return owner != nullptr ? owner->sink_resume(previous) : false;
    };
    auto registration = reg.register_sink(std::move(sink));
    if (!registration.has_value()) {
        return false;
    }
    pressure_registration = std::move(*registration);
    attached_registry = &reg;
    return true;
}

void detail::CapturePressureHostImpl::detach() noexcept {
    pressure_registration.unregister();
    attached_registry = nullptr;
}

CapturePressureHost::CapturePressureHost(CapturePipelineService& pipeline, FramePool& pool,
                                         HeavyBudget budget)
    : budget_(budget),
      impl_(std::make_unique<detail::CapturePressureHostImpl>(pipeline, pool, budget)) {
    // A pressure host with no budget to enforce is a silent no-op - the spec's "undeclared"
    // case. This is a caller-bug precondition (like `CompletionQueue`'s zero capacity), so it
    // throws at the boundary; the steady paths (reserve/release/relieve) stay error-as-value.
    if (!validate(budget).has_value()) {
        throw std::invalid_argument("capture pressure host budget must declare at least one field");
    }
    impl_->owner = this;
    // The pipeline charges this host's tracker through the pointer its ctor took. That pointer
    // must be `&tracker()` of the host built *before* the pipeline - the construction-order note
    // in the header. This ctor does not (and cannot) re-point an already-built pipeline.
}

CapturePressureHost::~CapturePressureHost() = default;

bool CapturePressureHost::attach(PressureRegistry& registry) {
    return impl_->attach(registry);
}

void CapturePressureHost::detach() noexcept {
    impl_->detach();
}

std::uint64_t CapturePressureHost::trim_queued() noexcept {
    return impl_->pipeline != nullptr ? impl_->pipeline->drop_queued_frames() : 0;
}

std::uint64_t CapturePressureHost::shrink_arena_to(std::uint64_t target) noexcept {
    // "Shrink on return" (spec section 7 rule 3 rung 2) in accounting form: the tracker cap
    // comes down to `target`, but never below what is currently live - a shrink that evicted an
    // outstanding lease would break rule 4, and a cap below live would make every later release
    // look like an over-release. The pool drains toward the cap as leases return; the cap itself
    // is the enforcement.
    const HeavyBudget current = impl_->tracker_ptr->budget();
    const std::uint64_t live_now = impl_->tracker_ptr->live(HeavyBudgetField::CpuArenaBytes);
    const std::uint64_t wanted = target < live_now ? live_now : target;
    if (current.cpu_arena_bytes == wanted) {
        return wanted;
    }
    HeavyBudget next = current;
    next.cpu_arena_bytes = wanted;
    // set_budget can only refuse a nonzero cap below live use; `wanted` is floored at live
    // above, so a refusal here would mean the tracker raced us - keep the floored value as
    // the cap we report either way (the tracker's own budget is the enforcement).
    const auto installed = impl_->tracker_ptr->set_budget(next);
    if (!installed.has_value()) {
        return impl_->tracker_ptr->live(HeavyBudgetField::CpuArenaBytes);
    }
    budget_ = impl_->tracker_ptr->budget();
    return wanted;
}

void CapturePressureHost::degrade() noexcept {
    impl_->degraded = true;
}

void CapturePressureHost::resume() noexcept {
    impl_->degraded = false;
    // App override: clear the registry's Paused state too, so no later automatic offer fires.
    impl_->pressure_registration.mark_active();
}

bool CapturePressureHost::degraded() const noexcept {
    return impl_->degraded;
}

std::size_t CapturePressureHost::step_once() {
    if (impl_->degraded || impl_->pipeline == nullptr) {
        return 0;
    }
    return impl_->pipeline->step_once();
}

HeavyBudgetTracker& CapturePressureHost::tracker() noexcept {
    return *impl_->tracker_ptr;
}

const HeavyBudgetTracker& CapturePressureHost::tracker() const noexcept {
    return *impl_->tracker_ptr;
}

bool CapturePressureHost::adopt_tracker(HeavyBudgetTracker& adopted) noexcept {
    // Reject adoption once either tracker has charged anything: the pipeline's charges would
    // then be split across two trackers and every counter read afterwards would lie. Adoption
    // is a pre-first-step act (see the header).
    if (impl_->tracker_ptr->snapshot().allocations_rejected != 0 ||
        impl_->tracker_ptr->live(HeavyBudgetField::CpuArenaBytes) != 0 ||
        adopted.live(HeavyBudgetField::CpuArenaBytes) != 0 ||
        adopted.live(HeavyBudgetField::Leases) != 0) {
        return false;
    }
    impl_->tracker_ptr = &adopted;
    budget_ = adopted.budget();
    return true;
}

HeavyCounters CapturePressureHost::counters() const noexcept {
    return impl_->tracker_ptr->snapshot();
}

std::uint64_t CapturePressureHost::live_arena_bytes() const noexcept {
    return impl_->tracker_ptr->live(HeavyBudgetField::CpuArenaBytes);
}

HeavyBudgetError CapturePressureHost::last_refusal() const noexcept {
    return impl_->tracker_ptr->last_refusal();
}

MemoryDeclaration CapturePressureHost::memory_declaration() const noexcept {
    // The pool's honest split (header): one slot essential (the in-flight frame the pipeline
    // cannot run without), the rest reclaimable (idle slots + queued frames the trim rung
    // releases), staging scratch transient. Sizes come from the pool itself, so the declaration
    // cannot drift from the pool it was built over.
    const std::uint64_t slot_bytes = static_cast<std::uint64_t>(impl_->pool->max_frame_bytes());
    const std::uint64_t slots = static_cast<std::uint64_t>(impl_->pool->capacity());
    MemoryDeclaration declaration;
    declaration.essential_bytes = slot_bytes;
    declaration.reclaimable_bytes = slot_bytes * (slots > 0 ? slots - 1 : 0);
    declaration.transient_peak_bytes = slot_bytes;
    declaration.budget = budget_;
    return declaration;
}

std::uint64_t CapturePressureHost::sink_live_bytes() const noexcept {
    return impl_->tracker_ptr->live(HeavyBudgetField::CpuArenaBytes);
}

bool CapturePressureHost::sink_resume(ReclaimRung previous) noexcept {
    (void)previous;
    resume();
    return true;
}

std::uint64_t CapturePressureHost::sink_relieve(ReclaimRung rung) noexcept {
    // The ladder (spec section 7 rule 3), driven by the granted rung (the level x priority
    // matrix; this host declares P2): CacheTrim trims queued frames; BufferShrink also halves
    // the arena cap (shrink-on-return); PauseAndRelease degrades by stopping the step.
    std::uint64_t released = trim_queued();
    if (rung == ReclaimRung::CacheTrim || rung == ReclaimRung::None) {
        return released;
    }
    if (rung == ReclaimRung::BufferShrink) {
        // Shrink-on-return: halve the arena cap toward live (`shrink_arena_to` floors the target
        // at live, so a cap of zero - which would unbudget the field - is never installed here).
        // The released figure counts the trim only: a cap reduction frees no bytes by itself.
        const std::uint64_t current_cap = impl_->tracker_ptr->budget().cpu_arena_bytes;
        const std::uint64_t target = current_cap > 1 ? current_cap / 2 : current_cap;
        (void)shrink_arena_to(target);
        return released;
    }
    // PauseAndRelease (P3 at High/Critical): shrink the cap toward live, then degrade (stop
    // stepping). At High the historical ladder shrank without degrading; the matrix grants
    // PauseAndRelease at High to P3, so degrade is the rung's meaning — the test that pinned
    // High-shrink-not-degrade was written against the pre-matrix level ladder and now reads
    // the matrix row (see the test update). Degrade first trims (done above), so the stopped
    // state holds nothing queued.
    degrade();
    return released;
}

} // namespace tessera::appfw
