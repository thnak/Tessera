// SPDX-License-Identifier: MIT
//
// `PressureDetector` implementation (docs/specs/heavy-memory-v1.md sections 4.3 and 7). See the
// header for the contract; this TU owns the three rules that interact:
//
//   * staging: producer signals land in per-kind atomic counters and post at most one
//     completion (the `ObservablePublisher` post-once shape) - never a relieve inline;
//   * escalation: arrival-order application of the header's table under a clock cooldown, so a
//     refusal storm relieves once per level-step;
//   * de-escalation: `tick()` steps down after a continuous quiet interval under the soft
//     ceiling.
//
// The diagnostic line is formatted here, on the UI thread, once per escalation - the only
// allocation on this path, and the section 4.3 emission itself. Names and sizes only.

#include "tessera/appfw/pressure_detector.hpp"
#include "tessera/appfw/pressure_recovery.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace tessera::appfw {
namespace {

[[nodiscard]] bool finite_non_negative(double value) noexcept {
    return std::isfinite(value) && value >= 0.0;
}

[[nodiscard]] std::uint8_t level_rank(PressureLevel level) noexcept {
    return static_cast<std::uint8_t>(level);
}

[[nodiscard]] PressureLevel level_of_rank(std::uint8_t rank) noexcept {
    return static_cast<PressureLevel>(rank);
}

} // namespace

PressureDetector::PressureDetector(PressureRegistry& registry, runtime::Clock& clock,
                                   ui::UpdateScheduler& scheduler,
                                   runtime::CompletionQueue* completions,
                                   diagnostics::Logger* logger,
                                   diagnostics::MetricsRegistry* metrics,
                                   PressureDetectorConfig config)
    : registry_(&registry),
      clock_(&clock),
      completions_(completions),
      logger_(logger),
      metrics_(metrics),
      config_(config),
      level_cell_(scheduler, std::string{"none"}),
      live_bytes_cell_(scheduler, 0) {
    if (!finite_non_negative(config_.cooldown_seconds)) {
        config_.cooldown_seconds = 0.0;
    }
    if (!finite_non_negative(config_.deescalation_quiet_seconds)) {
        config_.deescalation_quiet_seconds = 0.0;
    }
    if (config_.refusals_to_critical == 0) {
        config_.refusals_to_critical = 1;
    }
    if (!finite_non_negative(config_.resume_backoff_seconds)) {
        config_.resume_backoff_seconds = 0.0;
    }
    if (!finite_non_negative(config_.resume_backoff_max_seconds)) {
        config_.resume_backoff_max_seconds = 0.0;
    }
    if (!finite_non_negative(config_.resume_flap_window_seconds)) {
        config_.resume_flap_window_seconds = 0.0;
    }
    if (metrics_ != nullptr) {
        escalations_metric_ = metrics_->add_counter("heavy.pressure.escalations");
        resume_refusals_metric_ = metrics_->add_counter("heavy.pressure.resume_refusals");
    }
}

PressureDetector::~PressureDetector() {
    for (std::size_t index = 0; index < tracker_count_; ++index) {
        if (trackers_[index] != nullptr) {
            trackers_[index]->set_refusal_hook(nullptr, nullptr);
        }
    }
}

void PressureDetector::observe_tracker(HeavyBudgetTracker& tracker) noexcept {
    for (std::size_t index = 0; index < tracker_count_; ++index) {
        if (trackers_[index] == &tracker) {
            return;
        }
    }
    if (tracker_count_ >= sizeof(trackers_) / sizeof(trackers_[0])) {
        return;
    }
    trackers_[tracker_count_++] = &tracker;
    tracker.set_refusal_hook(&PressureDetector::refusal_hook, this);
}

void PressureDetector::unobserve_tracker(HeavyBudgetTracker& tracker) noexcept {
    for (std::size_t index = 0; index < tracker_count_; ++index) {
        if (trackers_[index] == &tracker) {
            tracker.set_refusal_hook(nullptr, nullptr);
            trackers_[index] = trackers_[tracker_count_ - 1];
            trackers_[tracker_count_ - 1] = nullptr;
            --tracker_count_;
            return;
        }
    }
}

void PressureDetector::refusal_hook(void* context, const HeavyBudgetError& error) noexcept {
    // Only `BudgetExceeded` escalates (spec section 7). The tracker already guarantees that
    // (the hook fires only on that path), but the kind check keeps this entry honest if the
    // tracker ever grows a second notifying path.
    if (context == nullptr || error.kind != HeavyBudgetErrorKind::BudgetExceeded) {
        return;
    }
    static_cast<PressureDetector*>(context)->stage(PressureSignal::BudgetRefusal);
}

void PressureDetector::on_os_hint(hal::MemoryPressureLevel level) noexcept {
    stage(PressureSignal::OsHint, level);
}

void PressureDetector::note_refusal() noexcept {
    stage(PressureSignal::BudgetRefusal);
}

void PressureDetector::note_allocation_failure() noexcept {
    stage(PressureSignal::AllocationFailure);
}

void PressureDetector::stage(PressureSignal signal, hal::MemoryPressureLevel level) noexcept {
    switch (signal) {
    case PressureSignal::OsHint:
        switch (level) {
        case hal::MemoryPressureLevel::Advisory:
            staged_os_hints_advisory_.fetch_add(1, std::memory_order_relaxed);
            break;
        case hal::MemoryPressureLevel::High:
            staged_os_hints_high_.fetch_add(1, std::memory_order_relaxed);
            break;
        case hal::MemoryPressureLevel::Critical:
            staged_os_hints_critical_.fetch_add(1, std::memory_order_relaxed);
            break;
        }
        break;
    case PressureSignal::BudgetRefusal:
        staged_refusals_.fetch_add(1, std::memory_order_relaxed);
        break;
    case PressureSignal::AllocationFailure:
        staged_alloc_failures_.fetch_add(1, std::memory_order_relaxed);
        break;
    case PressureSignal::DeclaredBudget:
    case PressureSignal::DriverBudgetShrink:
        // GPU threshold signals are evaluated from checkpoint state in `tick`, never staged.
        return;
    }
    staged_.fetch_add(1, std::memory_order_relaxed);
    if (completions_ != nullptr) {
        post_once();
    }
    // Direct mode (no queue): the caller promises UI-thread calls, and `tick()` applies inline.
    // Nothing to do here - the staged counters are the mailbox.
}

void PressureDetector::post_once() noexcept {
    if (!drain_pending_.exchange(true, std::memory_order_seq_cst)) {
        const bool posted = completions_->post(config_.priority, [this] { drain_staged(); });
        if (posted) {
            completions_posted_.fetch_add(1, std::memory_order_relaxed);
        } else {
            // The bounded queue refused: clear the flag so the next signal retries the post.
            // The staged counts are not lost - the owner's next tick still applies them.
            drain_pending_.store(false, std::memory_order_seq_cst);
        }
    }
}

void PressureDetector::drain_staged() noexcept {
    // Queue mode: the coalesced completion body. Applies whatever is staged, then clears the
    // pending flag and re-posts if a signal landed during the apply (the publisher's re-arm),
    // so no wake is lost and none is duplicated.
    (void)tick();
    drain_pending_.store(false, std::memory_order_seq_cst);
    if (staged_.load(std::memory_order_relaxed) != 0 &&
        !drain_pending_.exchange(true, std::memory_order_seq_cst)) {
        post_once();
    }
}

void PressureDetector::tick() {
    const double now = clock_->now_seconds();
    const std::uint64_t hints_advisory =
        staged_os_hints_advisory_.exchange(0, std::memory_order_acq_rel);
    const std::uint64_t hints_high = staged_os_hints_high_.exchange(0, std::memory_order_acq_rel);
    const std::uint64_t hints_critical =
        staged_os_hints_critical_.exchange(0, std::memory_order_acq_rel);
    const std::uint64_t hints = hints_advisory + hints_high + hints_critical;
    const std::uint64_t refusals = staged_refusals_.exchange(0, std::memory_order_acq_rel);
    const std::uint64_t failures = staged_alloc_failures_.exchange(0, std::memory_order_acq_rel);
    staged_.store(0, std::memory_order_relaxed);

    refusals_observed_.fetch_add(refusals, std::memory_order_relaxed);
    refusals_in_window_ += static_cast<std::uint32_t>(
        std::min<std::uint64_t>(refusals, std::numeric_limits<std::uint32_t>::max()));

    const bool cooldown_elapsed = last_escalation_seconds_ < 0.0 ||
                                  (now - last_escalation_seconds_) >= config_.cooldown_seconds;

    // Apply in header precedence: allocation failure (Critical) first, then refusals, then the OS
    // hint (its own level) - the strongest signal wins the tick, and weaker ones staged in the same
    // beat do not relieve a second time below it.
    PressureSignal applied_signal = PressureSignal::OsHint;
    bool applied = false;
    if (failures > 0 && cooldown_elapsed) {
        applied = escalate_to(PressureLevel::Critical, PressureSignal::AllocationFailure, now);
        applied_signal = PressureSignal::AllocationFailure;
    }
    if (!applied && refusals > 0 && cooldown_elapsed) {
        PressureLevel target = PressureLevel::High;
        if (refusals_in_window_ >= config_.refusals_to_critical ||
            (has_committed_ && committed_value_ == PressureLevel::High)) {
            target = PressureLevel::Critical;
        }
        applied = escalate_to(target, PressureSignal::BudgetRefusal, now);
        applied_signal = PressureSignal::BudgetRefusal;
    }
    if (!applied && refusals > 0 && !cooldown_elapsed && has_committed_ &&
        committed_value_ == PressureLevel::High &&
        refusals_in_window_ >= config_.refusals_to_critical) {
        // The storm crossed the critical count inside the cooldown: the second level-step is
        // owed, not suppressed - the cooldown bounds one relieve per level-step per cooldown,
        // and a burst that proves the service still cannot allocate after a High relieve has
        // earned its Critical without waiting out the clock. Counted once here (the tick's
        // refusal total already landed in `refusals_in_window_`).
        applied = escalate_to(PressureLevel::Critical, PressureSignal::BudgetRefusal, now);
        applied_signal = PressureSignal::BudgetRefusal;
    }
    // GPU declared-budget threshold (issue #1790): over the effective ceiling escalates High;
    // the source distinguishes a declared crossing from a driver-budget-lowered ceiling. It is
    // state (the latest `note_gpu_memory` sample plus admitted live GpuBytes), not a staged
    // signal, so it is checked on every tick and counts as signal presence for the quiet rule.
    PressureSignal gpu_source = PressureSignal::DeclaredBudget;
    const bool gpu_over = gpu_threshold_exceeded(gpu_source);
    if (!applied && hints > 0 && cooldown_elapsed) {
        // The strongest staged hint wins the tick; its level maps directly to the detector level
        // (issue #1789, os-events-v1.md section 2.5), and escalate_to still refuses to step down.
        // A Critical (or equal-High) hint takes precedence over the GPU High threshold; a weaker
        // Advisory hint yields to a GPU threshold crossing.
        const hal::MemoryPressureLevel level =
            hints_critical > 0 ? hal::MemoryPressureLevel::Critical
                               : (hints_high > 0 ? hal::MemoryPressureLevel::High
                                                 : hal::MemoryPressureLevel::Advisory);
        if (!gpu_over || level != hal::MemoryPressureLevel::Advisory) {
            applied = escalate_to(pressure_level_from_hint(level), PressureSignal::OsHint, now);
            applied_signal = PressureSignal::OsHint;
        }
    }
    if (!applied && gpu_over && cooldown_elapsed) {
        applied = escalate_to(PressureLevel::High, gpu_source, now);
        if (applied) {
            applied_signal = gpu_source;
        }
    }
    (void)applied_signal;

    if (refusals == 0 && !applied) {
        // A tick with no refusal and no escalation breaks the critical window: the count that
        // escalates is a burst, not a lifetime total. An escalating tick keeps its count (the
        // refusal that just escalated still describes the burst that a post-cooldown refusal
        // escalates from). De-escalation's quiet rule separately requires the refusal-free
        // interval, so a still-broken service does not stand down early either.
        refusals_in_window_ = 0;
    }

    // Hysteresis bookkeeping: any staged signal this tick (applied or cooldown-suppressed)
    // breaks the quiet interval; the de-escalation rule re-arms from the next quiet tick.
    const bool any_signal = hints > 0 || refusals > 0 || failures > 0 || gpu_over;
    evaluate_deescalation(now, any_signal);
    if (!any_signal && !applied) {
        // Resume is offered on quiet ticks only: at most one sink per tick, and never while a
        // signal (or an escalation it produced) is still arriving.
        offer_resume(now);
    }
}

bool PressureDetector::escalate_to(PressureLevel target, PressureSignal signal,
                                   double now_seconds) {
    const std::uint8_t current_rank = has_committed_ ? level_rank(committed_value_) : 0;
    if (level_rank(target) <= current_rank && has_committed_) {
        // Already at or above the target: no relieve, no diagnostic - the storm rule counts
        // the refusal (done in `tick`) without re-asking sinks that were just asked.
        return false;
    }
    const std::uint64_t total_live = registry_->total_live_bytes();
    const PressureRelief relief =
        registry_->relieve(target, std::numeric_limits<std::uint64_t>::max(), now_seconds);
    has_committed_ = true;
    committed_value_ = target;
    committed_level_.store(static_cast<std::uint32_t>(level_rank(target)) + 1,
                           std::memory_order_relaxed);
    last_escalation_seconds_ = now_seconds;
    quiet_tracking_ = false;
    transitions_.fetch_add(1, std::memory_order_relaxed);
    escalations_.fetch_add(1, std::memory_order_relaxed);
    if (metrics_ != nullptr) {
        metrics_->increment(escalations_metric_, 1);
    }
    emit_diagnostic(signal, target, relief.released_bytes, total_live, now_seconds);
    publish_cells(total_live);
    return true;
}

void PressureDetector::evaluate_deescalation(double now_seconds, bool any_signal) {
    const std::uint64_t total_live = registry_->total_live_bytes();
    // Hysteresis (header): (a) signals absent this tick and no refusal in the window, AND
    // (b) headroom suffices — live total at or below the normal ceiling (either spelling of
    // the gate; the later non-zero one wins so a host migrating names keeps its wall).
    const std::uint64_t ceiling = config_.normal_ceiling_live_bytes != 0
                                      ? config_.normal_ceiling_live_bytes
                                      : config_.soft_ceiling_live_bytes;
    const bool headroom_ok = ceiling == 0 || total_live <= ceiling;
    const bool quiet_now = has_committed_ && !any_signal && refusals_in_window_ == 0 && headroom_ok;
    if (quiet_now) {
        if (!quiet_tracking_) {
            quiet_tracking_ = true;
            quiet_since_seconds_ = now_seconds;
        }
    } else {
        quiet_tracking_ = false;
    }
    if (has_committed_ && quiet_tracking_ &&
        (now_seconds - quiet_since_seconds_) >= config_.deescalation_quiet_seconds) {
        const std::uint8_t rank = level_rank(committed_value_);
        transitions_.fetch_add(1, std::memory_order_relaxed);
        deescalations_.fetch_add(1, std::memory_order_relaxed);
        if (rank == 0) {
            // Advisory -> Normal: standing down past the lowest rung clears the committed
            // level. The TSX cell reads "none" again.
            has_committed_ = false;
            committed_level_.store(kNoLevel, std::memory_order_relaxed);
            quiet_tracking_ = false;
            emit_diagnostic(PressureSignal::OsHint, PressureLevel::Advisory, 0, total_live,
                            now_seconds);
        } else {
            committed_value_ = level_of_rank(static_cast<std::uint8_t>(rank - 1));
            committed_level_.store(static_cast<std::uint32_t>(rank), std::memory_order_relaxed);
            emit_diagnostic(PressureSignal::OsHint, committed_value_, 0, total_live, now_seconds);
            // One rung per quiet interval: re-arm the quiet clock so the next step down waits
            // a full interval again instead of collapsing the ladder in one tick.
            quiet_since_seconds_ = now_seconds;
        }
    }
    publish_cells(total_live);
}

void PressureDetector::offer_resume(double now_seconds) {
    const double quiet = config_.deescalation_quiet_seconds;
    const double base =
        config_.resume_backoff_seconds > 0.0 ? config_.resume_backoff_seconds : quiet;
    const double cap =
        config_.resume_backoff_max_seconds > 0.0 ? config_.resume_backoff_max_seconds : base * 8.0;
    const double flap =
        config_.resume_flap_window_seconds > 0.0 ? config_.resume_flap_window_seconds : quiet;
    std::optional<PressureLevel> level;
    if (has_committed_) {
        level = committed_value_;
    }
    const PressureResumeResult result =
        registry_->resume_one(level, now_seconds, base, cap > base ? cap : base, flap);
    if (result.resumed()) {
        resumes_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (result.refused()) {
        resume_refusals_.fetch_add(1, std::memory_order_relaxed);
        if (metrics_ != nullptr) {
            metrics_->increment(resume_refusals_metric_, 1);
        }
        emit_resume_diagnostic(result, now_seconds);
        return;
    }
    if (result.outcome == PressureResumeOutcome::Deferred) {
        resume_deferred_.fetch_add(1, std::memory_order_relaxed);
    }
}

void PressureDetector::emit_resume_diagnostic(const PressureResumeResult& result,
                                              double now_seconds) {
    if (logger_ == nullptr) {
        return;
    }
    std::string message = "TESSERA_HEAVY_PRESSURE_RESUME_REFUSED: sink=";
    message += result.sink_name;
    message += " previous=";
    message += reclaim_rung_name(result.previous);
    message += " backoff_seconds=";
    message += std::to_string(result.backoff_seconds);
    message += " at_seconds=";
    message += std::to_string(now_seconds);
    diagnostics::LogRecord record;
    record.level = diagnostics::LogLevel::Warn;
    record.category = diagnostics::LogCategory::Memory;
    record.message = std::move(message);
    if (logger_->log(std::move(record))) {
        diagnostics_emitted_.fetch_add(1, std::memory_order_relaxed);
    }
}

void PressureDetector::publish_cells(std::uint64_t total_live_bytes) {
    const std::string level_word =
        has_committed_ ? std::string(pressure_level_name(committed_value_)) : std::string{"none"};
    (void)level_cell_.set(level_word);
    const auto live_int = static_cast<int>(std::min<std::uint64_t>(
        total_live_bytes, static_cast<std::uint64_t>(std::numeric_limits<int>::max())));
    (void)live_bytes_cell_.set(live_int);
}

void PressureDetector::emit_diagnostic(PressureSignal signal, PressureLevel level,
                                       std::uint64_t released, std::uint64_t total_live,
                                       double now_seconds) {
    if (logger_ == nullptr) {
        return;
    }
    // Names and sizes only (spec section 8): the signal, the level, the registry total and what
    // the relieve freed. Formatted once per escalation, here on the UI thread.
    std::string message = "TESSERA_HEAVY_PRESSURE: signal=";
    message += pressure_signal_name(signal);
    message += " level=";
    message += pressure_level_name(level);
    message += " live_bytes=";
    message += std::to_string(total_live);
    message += " released_bytes=";
    message += std::to_string(released);
    message += " at_seconds=";
    message += std::to_string(now_seconds);
    diagnostics::LogRecord record;
    record.level = diagnostics::LogLevel::Warn;
    record.category = diagnostics::LogCategory::Memory;
    record.message = std::move(message);
    if (logger_->log(std::move(record))) {
        diagnostics_emitted_.fetch_add(1, std::memory_order_relaxed);
    }
}

bool PressureDetector::relieve_at(std::string_view level_name) {
    PressureLevel level = PressureLevel::Advisory;
    bool recognized = true;
    if (level_name == pressure_level_name(PressureLevel::Advisory)) {
        level = PressureLevel::Advisory;
    } else if (level_name == pressure_level_name(PressureLevel::High)) {
        level = PressureLevel::High;
    } else if (level_name == pressure_level_name(PressureLevel::Critical)) {
        level = PressureLevel::Critical;
    } else {
        recognized = false;
    }
    if (!recognized) {
        return false;
    }
    const double now_seconds = clock_->now_seconds();
    const std::uint64_t total_live = registry_->total_live_bytes();
    (void)registry_->relieve(level, std::numeric_limits<std::uint64_t>::max(), now_seconds);
    has_committed_ = true;
    committed_value_ = level;
    committed_level_.store(static_cast<std::uint32_t>(level_rank(level)) + 1,
                           std::memory_order_relaxed);
    publish_cells(total_live);
    return true;
}

} // namespace tessera::appfw
