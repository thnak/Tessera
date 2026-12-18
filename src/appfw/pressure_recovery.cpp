// SPDX-License-Identifier: MIT
//
// Automatic pressure recovery for `PressureRegistry` (docs/specs/heavy-memory-v1.md section 7;
// ADR-138 section 9.1). Kept in its own TU so the registry's relieve/ordering file stays within
// the source-size budget. Contract in `pressure_registry.hpp` / `pressure_recovery.hpp`.

#include "tessera/appfw/pressure_recovery.hpp"
#include "tessera/appfw/pressure_registry.hpp"

#include <cmath>
#include <utility>

namespace tessera::appfw {

void PressureRegistry::mark_relieve_rung(std::uint64_t id, ReclaimRung rung,
                                         double now_seconds) noexcept {
    if (rung != ReclaimRung::PauseAndRelease && rung != ReclaimRung::Unload) {
        return;
    }
    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (!slot.used || slot.id != id) {
            continue;
        }
        if (rung == ReclaimRung::Unload) {
            // Unload is not resumable (the app restarts a P4 service through the runner).
            slot.state = SlotState::Active;
            slot.paused_rung = ReclaimRung::None;
            slot.paused_at_seconds = -1.0;
            slot.last_resumed_seconds = -1.0;
            slot.resume_backoff_seconds = 0.0;
            slot.next_resume_seconds = -1.0;
            slot.flap_penalty_applied = false;
            return;
        }
        if (slot.state != SlotState::Paused) {
            slot.paused_at_seconds = now_seconds;
            slot.next_resume_seconds = -1.0;
            slot.flap_penalty_applied = false;
        }
        slot.state = SlotState::Paused;
        slot.paused_rung = rung;
        return;
    }
}

PressureResumeResult PressureRegistry::resume_one(std::optional<PressureLevel> current_level,
                                                  double now_seconds, double retry_backoff_seconds,
                                                  double max_backoff_seconds,
                                                  double flap_window_seconds) {
    PressureResumeResult result;
    if (count_ == 0) {
        return result;
    }
    std::size_t pending_count = 0;
    for (std::size_t index = 0; index < capacity_; ++index) {
        const Slot& slot = slots_[index];
        if (!slot.used || slot.id == 0 || slot.state != SlotState::Paused || !slot.sink.resume) {
            continue;
        }
        bool safe = !current_level.has_value();
        if (current_level.has_value()) {
            const ReclaimRung rung = reclaim_rung_for(*current_level, slot.sink.priority);
            safe = rung != ReclaimRung::PauseAndRelease && rung != ReclaimRung::Unload;
        }
        if (!safe) {
            continue;
        }
        Pending pending;
        pending.id = slot.id;
        pending.live = slot.sink.live_bytes();
        pending.has_reclaimable = static_cast<bool>(slot.sink.live_reclaimable_bytes);
        pending.reclaimable =
            pending.has_reclaimable ? slot.sink.live_reclaimable_bytes() : pending.live;
        pending.priority_rank = static_cast<std::uint8_t>(slot.sink.priority);
        resume_pending_[pending_count++] = pending;
    }
    if (pending_count == 0) {
        return result;
    }
    // Same key as relieve (priority ascending, largest reclaimable first); iterated backwards
    // below, which is the exact reverse of the relieve order.
    const auto order_key = [](const Pending& entry) { return entry.reclaimable; };
    for (std::size_t i = 1; i < pending_count; ++i) {
        const Pending key = resume_pending_[i];
        std::size_t j = i;
        while (j > 0) {
            const Pending& ahead = resume_pending_[j - 1];
            const bool key_first =
                key.priority_rank < ahead.priority_rank ||
                (key.priority_rank == ahead.priority_rank && order_key(key) > order_key(ahead));
            if (!key_first) {
                break;
            }
            resume_pending_[j] = resume_pending_[j - 1];
            --j;
        }
        resume_pending_[j] = key;
    }
    const double base = std::isfinite(retry_backoff_seconds) && retry_backoff_seconds > 0.0
                            ? retry_backoff_seconds
                            : 0.0;
    const double cap_raw = std::isfinite(max_backoff_seconds) ? max_backoff_seconds : 0.0;
    const double cap = cap_raw > base ? cap_raw : base;
    const double flap =
        std::isfinite(flap_window_seconds) && flap_window_seconds > 0.0 ? flap_window_seconds : 0.0;
    const auto bump_backoff = [base, cap](double current) noexcept {
        if (base <= 0.0) {
            return 0.0;
        }
        if (current < base) {
            return base;
        }
        if (current >= cap) {
            return cap;
        }
        return current > cap * 0.5 ? cap : current * 2.0;
    };
    const auto settle_pause = [&](Slot& slot) noexcept {
        if (slot.flap_penalty_applied) {
            return;
        }
        slot.flap_penalty_applied = true;
        const bool short_after_resume =
            slot.last_resumed_seconds >= 0.0 && slot.paused_at_seconds >= 0.0 &&
            slot.paused_at_seconds >= slot.last_resumed_seconds &&
            (slot.paused_at_seconds - slot.last_resumed_seconds) <= flap;
        if (!short_after_resume) {
            slot.resume_backoff_seconds = 0.0;
            slot.next_resume_seconds = -1.0;
            return;
        }
        // A re-pause soon after success starts at twice the base delay (longer than the quiet
        // interval that got us here), then doubles on each flap/failure up to the cap.
        double next = bump_backoff(slot.resume_backoff_seconds);
        const double at_least = base * 2.0 > cap ? cap : base * 2.0;
        if (next < at_least) {
            next = at_least;
        }
        slot.resume_backoff_seconds = next;
        const double due = slot.paused_at_seconds + next;
        if (slot.next_resume_seconds < due) {
            slot.next_resume_seconds = due;
        }
    };
    bool saw_deferred = false;
    double least_wait = -1.0;
    for (std::size_t order = pending_count; order > 0; --order) {
        const Pending pending = resume_pending_[order - 1];
        std::size_t slot_index = capacity_;
        for (std::size_t index = 0; index < capacity_; ++index) {
            if (slots_[index].used && slots_[index].id == pending.id) {
                slot_index = index;
                break;
            }
        }
        if (slot_index == capacity_) {
            continue;
        }
        Slot& slot = slots_[slot_index];
        settle_pause(slot);
        if (slot.next_resume_seconds >= 0.0 && now_seconds < slot.next_resume_seconds) {
            saw_deferred = true;
            const double wait = slot.next_resume_seconds - now_seconds;
            if (least_wait < 0.0 || wait < least_wait) {
                least_wait = wait;
            }
            continue;
        }
        const std::uint64_t id = slot.id;
        const ReclaimRung previous = slot.paused_rung;
        slot.state = SlotState::Resuming;
        const std::size_t my_depth = ++relieve_depth_;
        const bool ok = slot.sink.resume ? slot.sink.resume(previous) : false;
        Slot& after = slots_[slot_index];
        const bool still_mine = after.used && after.id == id;
        if (ok) {
            if (still_mine) {
                after.state = SlotState::Active;
                after.paused_rung = ReclaimRung::None;
                after.paused_at_seconds = -1.0;
                after.next_resume_seconds = -1.0;
                after.last_resumed_seconds = now_seconds;
                after.flap_penalty_applied = false;
            }
            ++resumed_;
            result.outcome = PressureResumeOutcome::Resumed;
            result.previous = previous;
        } else {
            const double backoff = bump_backoff(after.resume_backoff_seconds);
            if (still_mine) {
                after.state = SlotState::Paused;
                after.resume_backoff_seconds = backoff;
                after.next_resume_seconds = now_seconds + backoff;
                after.flap_penalty_applied = true;
            }
            ++resume_refused_;
            result.outcome = PressureResumeOutcome::Refused;
            result.previous = previous;
            result.backoff_seconds = backoff;
            result.sink_name = after.owned_name;
        }
        relieve_depth_ = my_depth - 1;
        if (relieve_depth_ == 0) {
            compact();
        }
        return result;
    }
    if (saw_deferred) {
        result.outcome = PressureResumeOutcome::Deferred;
        result.backoff_seconds = least_wait < 0.0 ? 0.0 : least_wait;
    }
    return result;
}

std::size_t PressureRegistry::paused_count() const noexcept {
    std::size_t paused = 0;
    for (std::size_t index = 0; index < capacity_; ++index) {
        const Slot& slot = slots_[index];
        if (slot.used && slot.id != 0 && slot.state != SlotState::Active) {
            ++paused;
        }
    }
    return paused;
}

PressureSinkState PressureRegistration::state() const noexcept {
    if (registry_ == nullptr || id_ == 0) {
        return PressureSinkState::Active;
    }
    for (std::size_t index = 0; index < registry_->capacity_; ++index) {
        const PressureRegistry::Slot& slot = registry_->slots_[index];
        if (slot.used && slot.id == id_) {
            if (slot.state == PressureRegistry::SlotState::Paused) {
                return PressureSinkState::Paused;
            }
            if (slot.state == PressureRegistry::SlotState::Resuming) {
                return PressureSinkState::Resuming;
            }
            return PressureSinkState::Active;
        }
    }
    return PressureSinkState::Active;
}

void PressureRegistration::mark_active() noexcept {
    if (registry_ == nullptr || id_ == 0) {
        return;
    }
    for (std::size_t index = 0; index < registry_->capacity_; ++index) {
        PressureRegistry::Slot& slot = registry_->slots_[index];
        if (!slot.used || slot.id != id_) {
            continue;
        }
        if (slot.state != PressureRegistry::SlotState::Paused) {
            return;
        }
        slot.state = PressureRegistry::SlotState::Active;
        slot.paused_rung = ReclaimRung::None;
        slot.paused_at_seconds = -1.0;
        slot.next_resume_seconds = -1.0;
        slot.flap_penalty_applied = false;
        return;
    }
}

} // namespace tessera::appfw
