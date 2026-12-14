// SPDX-License-Identifier: MIT
//
// `ProgressWatchdog` implementation (docs/specs/heavy-memory-v1.md section 7's tail). See the
// header for the contract. The three shapes that matter:
//
//   * the stamps live in a shared core (`note_progress` is two relaxed atomic adds on any
//     thread; the core outlives both the watchdog and the registration handle, so a late stamp
//     is a write into kept-alive memory, never a dangle - the `ServiceThread` core rule);
//   * the ladder is evaluated only in `pump`, on the owning thread, from sampled stamps -
//     producers never read a clock and never run actions;
//   * unregistration during a pump is tolerated the registry way: the slot is marked, the pass
//     skips it, and the core (shared) keeps any in-flight stamp write safe.

#include "tessera/appfw/progress_watchdog.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::appfw {

struct ProgressRegistration::Core {
    std::atomic<std::uint64_t> sequence{0};
    std::atomic<std::uint64_t> units{0};
    std::atomic<bool> expecting{true};
    std::atomic<std::uint8_t> state{0}; // StallState, packed for lock-free reads
    std::atomic<std::uint64_t> abandoned_episodes{0};
};

void ProgressRegistration::unregister() noexcept {
    if (watchdog_ != nullptr) {
        (void)watchdog_->unregister_id(id_);
    }
    watchdog_ = nullptr;
    id_ = 0;
    core_.reset();
}

void ProgressRegistration::note_progress() noexcept {
    if (core_) {
        core_->sequence.fetch_add(1, std::memory_order_relaxed);
    }
}

void ProgressRegistration::note_progress(std::uint64_t units) noexcept {
    if (core_) {
        core_->sequence.fetch_add(1, std::memory_order_relaxed);
        core_->units.fetch_add(units, std::memory_order_relaxed);
    }
}

void ProgressRegistration::set_expecting_progress(bool expecting) noexcept {
    if (core_) {
        core_->expecting.store(expecting, std::memory_order_release);
    }
}

StallState ProgressRegistration::state() const noexcept {
    if (!core_) {
        return StallState::Healthy;
    }
    return static_cast<StallState>(core_->state.load(std::memory_order_acquire));
}

std::uint64_t ProgressRegistration::progress_sequence() const noexcept {
    return core_ ? core_->sequence.load(std::memory_order_relaxed) : 0;
}

std::uint64_t ProgressRegistration::units_total() const noexcept {
    return core_ ? core_->units.load(std::memory_order_relaxed) : 0;
}

std::uint64_t ProgressRegistration::abandoned_episodes() const noexcept {
    return core_ ? core_->abandoned_episodes.load(std::memory_order_relaxed) : 0;
}

namespace {

[[nodiscard]] bool finite_positive(double value) noexcept {
    return std::isfinite(value) && value > 0.0;
}

[[nodiscard]] bool finite_non_negative(double value) noexcept {
    return std::isfinite(value) && value >= 0.0;
}

} // namespace

ProgressWatchdog::ProgressWatchdog(runtime::Clock& clock, ProgressWatchdogConfig config,
                                   diagnostics::Logger* logger,
                                   diagnostics::MetricsRegistry* metrics)
    : clock_(&clock),
      config_(config),
      logger_(logger),
      metrics_(metrics) {
    capacity_ = std::max<std::size_t>(config_.capacity, 1);
    slots_ = std::make_unique<Slot[]>(capacity_);
    if (!finite_positive(config_.poll_period_seconds)) {
        config_.poll_period_seconds = 1.0;
    }
    if (metrics_ != nullptr) {
        suspected_metric_ = metrics_->add_counter("heavy.watchdog.suspected_stalls");
        cancels_metric_ = metrics_->add_counter("heavy.watchdog.cancels_issued");
        abandoned_metric_ = metrics_->add_counter("heavy.watchdog.abandoned");
    }
}

ProgressWatchdog::~ProgressWatchdog() {
    stop_polling();
    // Registrations that outlive the watchdog detach (their `unregister()` becomes a no-op
    // against us, and their cores stay alive through their own handle - the registry rule).
    for (std::size_t index = 0; index < capacity_; ++index) {
        slots_[index].id = 0;
        slots_[index].used = false;
        slots_[index].core.reset();
    }
}

std::expected<ProgressRegistration, WatchdogRegistrationError>
ProgressWatchdog::register_progress(ProgressRegistrationConfig config) {
    const bool valid = !config.name.empty() && finite_positive(config.stall_threshold_seconds) &&
                       finite_non_negative(config.grace_seconds) &&
                       finite_non_negative(config.stop_grace_seconds);
    if (!valid || count_ == capacity_) {
        ++refused_;
        return std::unexpected(valid ? WatchdogRegistrationError::CapacityExceeded
                                     : WatchdogRegistrationError::InvalidRegistration);
    }
    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (slot.used) {
            continue;
        }
        auto core = std::make_shared<ProgressRegistration::Core>();
        core->expecting.store(config.expectation == ProgressExpectation::Active,
                              std::memory_order_relaxed);
        slot.used = true;
        slot.id = next_id_++;
        slot.core = core;
        slot.config = config;
        slot.state = StallState::Healthy;
        slot.last_progress_seconds = clock_->now_seconds();
        slot.state_since_seconds = slot.last_progress_seconds;
        slot.sampled_sequence = 0;
        slot.sampled_units = 0;
        slot.sampled = false;
        ++count_;
        return ProgressRegistration{core, this, slot.id};
    }
    ++refused_;
    return std::unexpected(WatchdogRegistrationError::CapacityExceeded);
}

bool ProgressWatchdog::unregister_id(std::uint64_t id) noexcept {
    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (slot.used && slot.id == id) {
            // Mid-pump unregistration (from a cancel action): null the id so the running pass
            // skips this slot; the core is released when the pass ends (the slot's shared_ptr
            // is the only thing keeping a stamp write that raced the pass safe).
            slot.id = 0;
            if (pump_depth_ == 0) {
                slot.used = false;
                slot.core.reset();
                slot.config = {};
            }
            --count_;
            return true;
        }
    }
    return false;
}

void ProgressWatchdog::pump() {
    pump(clock_->now_seconds());
}

void ProgressWatchdog::pump(double now_seconds) {
    ++pump_depth_;
    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (!slot.used || slot.id == 0 || !slot.core) {
            continue;
        }
        const bool finished =
            slot.config.finished != nullptr && slot.config.finished(slot.config.finished_context);
        const bool expecting = slot.core->expecting.load(std::memory_order_acquire);

        const std::uint64_t sequence = slot.core->sequence.load(std::memory_order_acquire);
        const std::uint64_t units = slot.core->units.load(std::memory_order_acquire);
        const bool progressed =
            !slot.sampled || sequence != slot.sampled_sequence || units != slot.sampled_units;
        slot.sampled = true;
        slot.sampled_sequence = sequence;
        slot.sampled_units = units;

        if (finished || !expecting) {
            // Paused or finished: no episode accrues, and the clock re-bases so resumption
            // starts a full fresh threshold (the idle-capture-thread rule).
            if (slot.state != StallState::Healthy) {
                slot.state = StallState::Healthy;
                slot.core->state.store(static_cast<std::uint8_t>(StallState::Healthy),
                                       std::memory_order_release);
            }
            slot.last_progress_seconds = now_seconds;
            slot.state_since_seconds = now_seconds;
            continue;
        }

        if (progressed) {
            slot.last_progress_seconds = now_seconds;
            if (slot.state != StallState::Healthy) {
                slot.state = StallState::Healthy;
                slot.state_since_seconds = now_seconds;
                slot.core->state.store(static_cast<std::uint8_t>(StallState::Healthy),
                                       std::memory_order_release);
            }
            continue;
        }

        const double silent_for = now_seconds - slot.last_progress_seconds;
        switch (slot.state) {
        case StallState::Healthy:
            if (silent_for >= slot.config.stall_threshold_seconds) {
                slot.state = StallState::Suspected;
                slot.state_since_seconds = now_seconds;
                slot.core->state.store(static_cast<std::uint8_t>(StallState::Suspected),
                                       std::memory_order_release);
                suspected_.fetch_add(1, std::memory_order_relaxed);
                if (metrics_ != nullptr) {
                    metrics_->increment(suspected_metric_, 1);
                }
                emit_diagnostic(slot.config.name, StallState::Suspected, silent_for, sequence,
                                units);
            }
            break;
        case StallState::Suspected:
            if (now_seconds - slot.state_since_seconds >= slot.config.grace_seconds) {
                slot.state = StallState::Cancelling;
                slot.state_since_seconds = now_seconds;
                slot.core->state.store(static_cast<std::uint8_t>(StallState::Cancelling),
                                       std::memory_order_release);
                cancels_issued_.fetch_add(1, std::memory_order_relaxed);
                if (metrics_ != nullptr) {
                    metrics_->increment(cancels_metric_, 1);
                }
                emit_diagnostic(slot.config.name, StallState::Cancelling, silent_for, sequence,
                                units);
                // Cooperate: invoke the owner's action and cancel its linked source. Both run
                // here, on the pump thread, bounded by the owner's contract (header).
                if (slot.config.cancel_action != nullptr) {
                    slot.config.cancel_action(slot.config.cancel_context);
                }
                if (slot.config.cancel_source != nullptr) {
                    slot.config.cancel_source->cancel(runtime::CancelReason::Watchdog);
                }
            }
            break;
        case StallState::Cancelling:
            if (now_seconds - slot.state_since_seconds >= slot.config.stop_grace_seconds) {
                slot.state = StallState::Abandoned;
                slot.state_since_seconds = now_seconds;
                slot.core->state.store(static_cast<std::uint8_t>(StallState::Abandoned),
                                       std::memory_order_release);
                slot.core->abandoned_episodes.fetch_add(1, std::memory_order_relaxed);
                abandoned_.fetch_add(1, std::memory_order_relaxed);
                if (metrics_ != nullptr) {
                    metrics_->increment(abandoned_metric_, 1);
                }
                emit_diagnostic(slot.config.name, StallState::Abandoned, silent_for, sequence,
                                units);
                // Quarantine only: the registration stays accounted (the slot is the visible
                // cost) until the owner finishes or unregisters it. No forced kill - see the
                // header. A later progress stamp clears the episode back to Healthy.
            }
            break;
        case StallState::Abandoned:
            // Staying abandoned is silent: one diagnostic per episode, already emitted. Progress
            // (handled above) is the only way out.
            break;
        }
    }
    --pump_depth_;
    if (pump_depth_ == 0) {
        // Compact slots unregistered mid-pass (id nulled): drop their core/config now that no
        // pass walks them, mirroring the registry's compact().
        for (std::size_t index = 0; index < capacity_; ++index) {
            Slot& slot = slots_[index];
            if (slot.used && slot.id == 0) {
                slot.used = false;
                slot.core.reset();
                slot.config = {};
            }
        }
    }
}

bool ProgressWatchdog::start_polling(runtime::TimerQueue& timers,
                                     runtime::CompletionQueue& completions) {
    if (polling_) {
        return true;
    }
    if (!finite_positive(config_.poll_period_seconds)) {
        return false;
    }
    const double now = clock_->now_seconds();
    const auto id = timers.schedule_periodic(now + config_.poll_period_seconds,
                                             config_.poll_period_seconds, [this] { post_tick(); });
    if (!id.has_value()) {
        return false;
    }
    polling_timers_ = &timers;
    polling_queue_ = &completions;
    polling_timer_ = *id;
    polling_ = true;
    return true;
}

void ProgressWatchdog::stop_polling() noexcept {
    if (polling_timer_.has_value() && polling_timers_ != nullptr) {
        (void)polling_timers_->cancel(*polling_timer_);
    }
    polling_timer_.reset();
    polling_timers_ = nullptr;
    polling_queue_ = nullptr;
    polling_ = false;
}

void ProgressWatchdog::post_tick() noexcept {
    // Timer thread: only stage and post. The ladder runs in `tick_from_queue` on the UI thread,
    // post-once coalesced like the detector (a burst of fires is one tick). The pending flag is
    // set BEFORE the post so a queue run racing this fire sees the tick as owned; if the post
    // itself is refused (bounded queue full), the flag clears so the next fire retries.
    if (polling_queue_ == nullptr) {
        return;
    }
    if (!tick_pending_.exchange(true, std::memory_order_seq_cst)) {
        const bool posted = polling_queue_->post(runtime::CompletionPriority::Visible,
                                                 [this] { tick_from_queue(); });
        if (!posted) {
            tick_pending_.store(false, std::memory_order_seq_cst);
        }
    }
}

void ProgressWatchdog::tick_from_queue() noexcept {
    pump(clock_->now_seconds());
    tick_pending_.store(false, std::memory_order_seq_cst);
    // A fire that landed during the pump re-posts once (the publisher re-arm).
    if (polling_ && polling_queue_ != nullptr &&
        !tick_pending_.exchange(true, std::memory_order_seq_cst)) {
        const bool posted = polling_queue_->post(runtime::CompletionPriority::Visible,
                                                 [this] { tick_from_queue(); });
        if (!posted) {
            tick_pending_.store(false, std::memory_order_seq_cst);
        }
    }
}

void ProgressWatchdog::emit_diagnostic(std::string_view name, StallState state, double age_seconds,
                                       std::uint64_t sequence, std::uint64_t units) {
    if (logger_ == nullptr) {
        return;
    }
    // Names, sizes and ages only (spec section 8): never payload, never a sample.
    std::string message = "TESSERA_HEAVY_STALL: name=";
    message += name;
    message += " state=";
    message += stall_state_name(state);
    message += " silent_seconds=";
    message += std::to_string(age_seconds);
    message += " sequence=";
    message += std::to_string(sequence);
    message += " units=";
    message += std::to_string(units);
    diagnostics::LogRecord record;
    record.level = diagnostics::LogLevel::Warn;
    record.category = diagnostics::LogCategory::Memory;
    record.message = std::move(message);
    if (logger_->log(std::move(record))) {
        diagnostics_emitted_.fetch_add(1, std::memory_order_relaxed);
    }
}

} // namespace tessera::appfw
