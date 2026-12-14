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
      capacity_(std::max<std::size_t>(capacity, 1)) {}

PressureRegistry::~PressureRegistry() {
    // Registrations outliving the registry detach themselves (their `unregister()` becomes a
    // no-op) because the slots they point at are about to free. Nulling the id on every live
    // slot is what makes that safe without a back-pointer list.
    for (std::size_t index = 0; index < capacity_; ++index) {
        slots_[index].id = 0;
        slots_[index].used = false;
        slots_[index].sink = {};
    }
}

std::expected<PressureRegistration, PressureRegistrationError>
PressureRegistry::register_sink(PressureSink sink) {
    if (sink.name.empty() || !sink.live_bytes || !sink.relieve || count_ == capacity_) {
        ++refused_;
        return std::unexpected(count_ == capacity_ && !sink.name.empty() && sink.live_bytes &&
                                       sink.relieve
                                   ? PressureRegistrationError::CapacityExceeded
                                   : PressureRegistrationError::InvalidSink);
    }
    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (!slot.used) {
            slot.used = true;
            slot.id = next_id_++;
            slot.sink = std::move(sink);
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
                slot.used = false;
                slot.id = 0;
                slot.sink = {};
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
    // order is by slot index, and `relieve`'s snapshot reads live-bytes per sink before sorting,
    // so hole reuse can only affect tie order between equal-live sinks (documented there).
    for (std::size_t index = 0; index < capacity_; ++index) {
        Slot& slot = slots_[index];
        if (slot.used && slot.id == 0) {
            slot.used = false;
            slot.sink.live_bytes = nullptr;
            slot.sink.relieve = nullptr;
            slot.sink.name = {};
        }
    }
}

PressureRelief PressureRegistry::relieve(PressureLevel level) {
    PressureRelief relief;
    relief.level = level;
    if (count_ == 0) {
        return relief;
    }

    // Snapshot the order before any sink runs: largest live-bytes first, registration order
    // breaking ties (a stable sort over slots in index order, which is registration order modulo
    // reuse of freed slots - a reused slot's sink is the newest, and its live bytes still order
    // it). `live_bytes` is read once per sink here, so a sink that grows during the pass does
    // not reorder the pass it is in.
    std::size_t pending_count = 0;
    for (std::size_t index = 0; index < capacity_; ++index) {
        const Slot& slot = slots_[index];
        if (slot.used && slot.id != 0) {
            pending_[pending_count] = Pending{slot.id, slot.sink.live_bytes()};
            ++pending_count;
        }
    }
    // Stable insertion sort, largest first: `pending_` is bounded by construction capacity
    // (tens of sinks), so O(n^2) with zero allocation beats `std::stable_sort`, whose merge
    // buffer allocates on this steady path. Stability keeps registration order among equal
    // live figures, exactly as the sort did.
    for (std::size_t i = 1; i < pending_count; ++i) {
        const Pending key = pending_[i];
        std::size_t j = i;
        while (j > 0 && pending_[j - 1].live < key.live) {
            pending_[j] = pending_[j - 1];
            --j;
        }
        pending_[j] = key;
    }

    const std::size_t my_depth = ++relieve_depth_;
    for (std::size_t order_index = 0; order_index < pending_count; ++order_index) {
        // A nested `relieve` from an earlier callback recomputed `pending_` under this pass and
        // bumped the depth past us: our snapshot is stale, and the nested pass already asked
        // every live sink. Stop rather than walk a snapshot that no longer matches the table.
        if (relieve_depth_ != my_depth) {
            break;
        }
        const Pending pending = pending_[order_index];
        // A sink unregistered earlier in this pass (by another sink's callback, or its own
        // registration's destructor) must not be called: its id is nulled, so this check is the
        // whole of the "not called again" rule.
        if (!is_registered(pending.id)) {
            continue;
        }
        // Call through the stored functor without copying it: copying a `std::function` whose
        // target exceeds the small-buffer can allocate, and `relieve` must not allocate on the
        // steady path. The deferred-nulling rule above is what makes this safe: a callback that
        // unregisters itself nulls its id but does not destroy the stored functor until
        // `compact()` runs after the pass, so the functor outlives its own call.
        bool found = false;
        for (std::size_t index = 0; index < capacity_; ++index) {
            Slot& slot = slots_[index];
            if (slot.used && slot.id == pending.id) {
                relief.released_bytes += slot.sink.relieve(level);
                found = true;
                break;
            }
        }
        if (!found) {
            continue;
        }
        ++relief.sinks_asked;
    }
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
