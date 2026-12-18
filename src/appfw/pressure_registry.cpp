// SPDX-License-Identifier: MIT
//
// `PressureRegistry` (docs/specs/heavy-memory-v1.md section 7). See the header for the
// contract. The two shapes that matter here are borrowed from code that already carries them:
//
//   * the bounded fixed table with refuse-don't-grow registration (`BackgroundCoordinator`);
//   * the notify pass that tolerates unsubscription from inside a callback: snapshot the order
//     first, null the slot on removal while a pass runs, compact when it ends (`Observable`).
//
// Threading is the header's contract (UI-thread state, no lock): a lock here would only hide a
// caller that registers from a producer thread, which the spec forbids by construction - the
// producer reports through its tracker counters instead.

#include "tessera/appfw/pressure_registry.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw {

PressureRegistry::PressureRegistry(std::size_t capacity)
    : slots_(std::make_unique<Slot[]>(std::max<std::size_t>(capacity, 1))),
      pending_(std::make_unique<Pending[]>(std::max<std::size_t>(capacity, 1))),
      resume_pending_(std::make_unique<Pending[]>(std::max<std::size_t>(capacity, 1))),
      capacity_(std::max<std::size_t>(capacity, 1)) {}

PressureRegistry::~PressureRegistry() {
    // Registrations outliving the registry detach themselves (their `unregister()` becomes a
    // no-op) because the slots they point at are about to free. Nulling the id on every live
    // slot is what makes that safe without a back-pointer list.
    for (std::size_t index = 0; index < capacity_; ++index) {
        slots_[index] = Slot{};
    }
}

std::expected<PressureRegistration, PressureRegistrationError>
PressureRegistry::register_sink(PressureSink sink) {
    const bool priority_consistent = sink.priority != ReclaimPriority::P4 || sink.restartable;
    if (sink.name.empty() || !sink.live_bytes || !sink.relieve || !priority_consistent ||
        count_ == capacity_) {
        ++refused_;
        return std::unexpected(count_ == capacity_ && !sink.name.empty() && sink.live_bytes &&
                                       sink.relieve && priority_consistent
                                   ? PressureRegistrationError::CapacityExceeded
                                   : PressureRegistrationError::InvalidSink);
    }
    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (!slot.used) {
            slot = Slot{};
            slot.used = true;
            slot.id = next_id_++;
            slot.sink = std::move(sink);
            slot.owned_name.assign(slot.sink.name);
            ++count_;
            return PressureRegistration{this, slot.id};
        }
    }
    ++refused_;
    return std::unexpected(PressureRegistrationError::CapacityExceeded);
}

bool PressureRegistry::unregister_id(std::uint64_t id) noexcept {
    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (slot.used && slot.id == id) {
            if (relieve_depth_ != 0) {
                // Deferred reclamation: null the id so the running pass's `is_registered` check
                // skips this sink, and leave the functors for `compact()` to drop when the pass
                // ends. Erasing here would shift the storage the pass's snapshot indexes. The id
                // must be 0, NOT unset-used: a later `register_sink` in the same pass could
                // reuse the slot and collide with the pending snapshot's id.
                slot.id = 0;
                slot.used = true;
            } else {
                slot = Slot{};
            }
            --count_;
            return true;
        }
    }
    return false;
}

bool PressureRegistry::is_registered(std::uint64_t id) const noexcept {
    for (std::size_t index = 0; index < capacity_; ++index) {
        if (slots_[index].used && slots_[index].id == id) {
            return true;
        }
    }
    return false;
}

void PressureRegistry::compact() noexcept {
    // Drop the functors of slots unregistered mid-pass, in place. No compaction move: moving a
    // `std::function` whose target exceeds the small-buffer allocates, and this runs on the
    // relieve steady path. Holes stay as unused slots for `register_sink` to reuse; iteration
    // order is by slot index, and `relieve`'s snapshot reads live bytes per sink before sorting,
    // so hole reuse can only affect tie order between equal-priority sinks (documented there).
    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (slot.used && slot.id == 0) {
            slot = Slot{};
        }
    }
}

PressureRelief PressureRegistry::relieve(PressureLevel level, std::uint64_t needed_bytes,
                                         double now_seconds) {
    PressureRelief relief;
    relief.level = level;
    relief.sinks_total = static_cast<std::uint32_t>(count_);
    if (count_ == 0 || needed_bytes == 0) {
        return relief;
    }

    // Snapshot the order before any sink runs: declared priority ascending (P1 before P2
    // before P3 before P4 — least destructive first; P0 is never in the ask order), then
    // largest reclaimable first (a sink without a reclaimable query orders by its total live
    // bytes, the pre-priority rule), registration order breaking remaining ties. The sort is
    // stable over slots in index order (registration order modulo reuse of freed slots), so
    // the sequence is total and reproducible. Figures are read once per sink here, so a sink
    // that grows during the pass does not reorder the pass it is in.
    std::size_t pending_count = 0;
    for (std::size_t index = 0; index < capacity_; ++index) {
        const Slot& slot = slots_[index];
        if (!slot.used || slot.id == 0 || slot.sink.priority == ReclaimPriority::P0) {
            continue;
        }
        Pending pending;
        pending.id = slot.id;
        pending.live = slot.sink.live_bytes();
        pending.has_reclaimable = static_cast<bool>(slot.sink.live_reclaimable_bytes);
        pending.reclaimable =
            pending.has_reclaimable ? slot.sink.live_reclaimable_bytes() : pending.live;
        pending.priority_rank = static_cast<std::uint8_t>(slot.sink.priority);
        pending_[pending_count++] = pending;
    }
    const auto order_key = [](const Pending& entry) { return entry.reclaimable; };
    // Stable insertion sort, priority then largest-reclaimable: `pending_` is bounded by
    // construction capacity (tens of sinks), so O(n^2) with zero allocation beats
    // `std::stable_sort`, whose merge buffer allocates on this steady path.
    for (std::size_t i = 1; i < pending_count; ++i) {
        const Pending key = pending_[i];
        std::size_t j = i;
        while (j > 0) {
            const Pending& ahead = pending_[j - 1];
            const bool key_first =
                key.priority_rank < ahead.priority_rank ||
                (key.priority_rank == ahead.priority_rank && order_key(key) > order_key(ahead));
            if (!key_first) {
                break;
            }
            pending_[j] = pending_[j - 1];
            --j;
        }
        pending_[j] = key;
    }

    // One ask of one sink at `rung`, or 0 when the sink is gone. Counted by the caller.
    const auto ask_one = [this](std::uint64_t id, ReclaimRung rung) -> std::uint64_t {
        for (std::size_t index = 0; index < capacity_; ++index) {
            Slot& slot = slots_[index];
            if (slot.used && slot.id == id) {
                // Call through the stored functor without copying it (see the header): the
                // deferred-nulling rule keeps it alive across its own call.
                return slot.sink.relieve(rung);
            }
        }
        return 0;
    };

    const std::size_t my_depth = ++relieve_depth_;
    std::size_t asked_this_pass = 0;
    bool stopped_early = false;
    const auto pass_stale = [&] { return relieve_depth_ != my_depth; };

    // First pass: each eligible sink at its matrix rung. Stop-at-sufficient: once the released
    // total reaches `needed_bytes`, later sinks are not asked (honestly, in `sinks_asked`).
    for (std::size_t order_index = 0; order_index < pending_count; ++order_index) {
        if (pass_stale()) {
            break;
        }
        if (relief.released_bytes >= needed_bytes) {
            stopped_early = true;
            break;
        }
        const Pending pending = pending_[order_index];
        if (!is_registered(pending.id)) {
            continue;
        }
        // The rung is recomputed from the live slot (registration order/priority cannot change
        // under a pass; the snapshot's rank is only the ordering key).
        ReclaimRung rung = ReclaimRung::None;
        for (std::size_t index = 0; index < capacity_; ++index) {
            if (slots_[index].used && slots_[index].id == pending.id) {
                rung = reclaim_rung_for(level, slots_[index].sink.priority);
                break;
            }
        }
        if (rung == ReclaimRung::None) {
            continue;
        }
        relief.released_bytes += ask_one(pending.id, rung);
        mark_relieve_rung(pending.id, rung, now_seconds);
        ++relief.sinks_asked;
        ++asked_this_pass;
    }

    // Second pass (High only): restartable P4 sinks unload only if the first pass still falls
    // short of the need. At Critical they already unloaded on the first pass (the matrix).
    if (!pass_stale() && level == PressureLevel::High && relief.released_bytes < needed_bytes) {
        for (std::size_t order_index = 0; order_index < pending_count; ++order_index) {
            if (pass_stale()) {
                break;
            }
            if (relief.released_bytes >= needed_bytes) {
                stopped_early = true;
                break;
            }
            const Pending pending = pending_[order_index];
            if (pending.priority_rank != static_cast<std::uint8_t>(ReclaimPriority::P4)) {
                continue;
            }
            if (!is_registered(pending.id)) {
                continue;
            }
            relief.released_bytes += ask_one(pending.id, ReclaimRung::Unload);
            mark_relieve_rung(pending.id, ReclaimRung::Unload, now_seconds);
            ++relief.sinks_asked;
            ++asked_this_pass;
        }
    }
    (void)asked_this_pass;
    relief.stopped_early =
        stopped_early && needed_bytes != std::numeric_limits<std::uint64_t>::max();
    // Restore the depth this pass found (a nested pass that ran and finished already restored
    // it to `my_depth`). Only the outermost pass compacts: an inner pass's compaction would
    // shift slots under the outer pass's still-live snapshot read.
    relieve_depth_ = my_depth - 1;
    if (relieve_depth_ == 0) {
        compact();
    }
    return relief;
}

std::uint64_t PressureRegistry::total_live_bytes() {
    std::uint64_t total = 0;
    for (std::size_t index = 0; index < capacity_; ++index) {
        const Slot& slot = slots_[index];
        if (slot.used && slot.id != 0 && slot.sink.live_bytes) {
            total += slot.sink.live_bytes();
        }
    }
    return total;
}

void PressureRegistration::unregister() noexcept {
    if (registry_ != nullptr) {
        registry_->unregister_id(id_);
        registry_ = nullptr;
    }
    id_ = 0;
}

} // namespace tessera::appfw
