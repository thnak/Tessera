// SPDX-License-Identifier: MIT
//
// A flat open-addressed index from a text request to an entry in a recency list, shared by the
// layout measure cache (text_measure_cache.cpp) and the paint request cache
// (paint/text_request_cache.hpp). Both keep their entries in a std::list carrying the exact LRU
// order and need an index the list cannot give: a lookup touches one bucket-array slot and, on a
// matching hash, the entry itself - no bucket -> hash-node -> iterator -> entry chase, no prime
// divisor. Power-of-two masking, linear probing, load factor below one half (grow at >50%), and
// backward-shift deletion, so no tombstones ever accumulate. The entry owns its key; the index
// holds only (hash, list iterator), so growth moves slots, never entries, and a pointer find()
// returned to a caller stays valid until the next insert (the list nodes never move).
//
// Not thread-safe, like the lists it indexes: callers serialize access (the measure cache is used
// from the layout thread, the paint caches from the paint path).

#pragma once

#include "tessera/ui/text/text_cache_key.hpp"

#include <algorithm>
#include <cstddef>
#include <list>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::text::detail {

// The key a lookup is built from: borrowed views, so a lookup copies nothing and allocates
// nothing. An entry is compared against one of these in place.
struct FlatKeyView {
    std::string_view text;
    const TextStyle* style;
    const TextConstraints* constraints;
};

template<typename Entry> inline bool flat_key_same(const Entry& entry, const FlatKeyView& key) {
    return entry.text == key.text && same_text_style(entry.style, *key.style) &&
           same_text_constraints(entry.constraints, *key.constraints);
}

// The value type is the list entry; `hash` is the entry's stored request hash (text_measure_cache
// keeps it in the entry; the paint cache computes it on insert and keeps it here, in the slot).
// `Entry` must carry `text`, `style` and `constraints` for flat_key_same. An offset-based index
// (SyncMemo) is a different shape and stays its own.
template<typename Entry> class FlatTextIndex {
public:
    using EntryList = std::list<Entry>;

    FlatTextIndex()
        : slots_(kMinCapacity) {}

    // The matching entry or an empty optional. A value-initialized list iterator is never
    // compared (the Debug STL aborts on it), so occupancy is an explicit flag.
    [[nodiscard]] std::optional<typename EntryList::iterator> find(const FlatKeyView& key,
                                                                   std::size_t hash) const {
        const std::size_t mask = slots_.size() - 1;
        for (std::size_t at = hash & mask;; at = (at + 1) & mask) {
            const Slot& slot = slots_[at];
            if (!slot.used()) {
                return std::nullopt;
            }
            if (slot.hash == hash && flat_key_same(*slot.entry, key)) {
                return slot.entry;
            }
        }
    }

    void insert(typename EntryList::iterator entry, std::size_t hash) {
        if ((count_ + 1) * 2 > slots_.size()) {
            grow();
        }
        place(Slot{hash, true, entry});
        ++count_;
    }

    void erase(typename EntryList::iterator entry, std::size_t hash) {
        const std::size_t mask = slots_.size() - 1;
        std::size_t hole = hash & mask;
        while (slots_[hole].entry != entry) {
            hole = (hole + 1) & mask;
        }
        // Backward-shift deletion: pull later members of the probe run into the hole so no
        // tombstones are needed.
        for (std::size_t next = (hole + 1) & mask; slots_[next].used(); next = (next + 1) & mask) {
            const std::size_t home = slots_[next].hash & mask;
            const bool movable =
                hole <= next ? (home <= hole || home > next) : (home <= hole && home > next);
            if (movable) {
                slots_[hole] = slots_[next];
                hole = next;
            }
        }
        slots_[hole] = Slot{};
        --count_;
    }

    void clear() {
        std::fill(slots_.begin(), slots_.end(), Slot{});
        count_ = 0;
    }

private:
    static constexpr std::size_t kMinCapacity = 16;

    struct Slot {
        std::size_t hash = 0;
        bool occupied = false;
        typename EntryList::iterator entry{};
        [[nodiscard]] bool used() const {
            return occupied;
        }
    };

    void place(Slot slot) {
        const std::size_t mask = slots_.size() - 1;
        std::size_t at = slot.hash & mask;
        while (slots_[at].used()) {
            at = (at + 1) & mask;
        }
        slots_[at] = slot;
    }

    void grow() {
        std::vector<Slot> old(slots_.size() * 2);
        old.swap(slots_);
        for (const Slot& slot : old) {
            if (slot.used()) {
                place(slot);
            }
        }
    }

    std::vector<Slot> slots_;
    std::size_t count_ = 0;
};

} // namespace tessera::ui::text::detail
