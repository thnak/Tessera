// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/core/slot_index.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui::style {

// The structure of a captured scene subtree, one slot per node: which node, its parent slot, its
// captured children, whether it is still live, and the node-to-slot lookup. Split out of
// `SceneStyleTree`, which keeps the selector views and the computed styles that are indexed by the
// same slot numbers. Slots are never renumbered: a retired slot stays in the tables as a dead
// entry, free for the next `add`, so every live slot's number stays valid.
class SlotTable {
public:
    static constexpr std::size_t kNone = SlotIndex::kNone;

    [[nodiscard]] std::size_t size() const noexcept {
        return nodes_.size();
    }
    [[nodiscard]] std::size_t live_count() const noexcept {
        return nodes_.size() - dead_;
    }
    [[nodiscard]] std::size_t dead_count() const noexcept {
        return dead_;
    }

    // Adds a live slot for `node` under `parent` (kNone for the root) and returns its number: a
    // retired slot when one is free (a list that hides and shows rows every frame then reuses its
    // slots instead of growing the tables until a rebuild), a new one at the end otherwise. A slot
    // number is only reused after `retire`, which dropped everything that was stored under it.
    std::size_t add(const Node& node, std::size_t parent);
    // Marks `slot` dead (free for reuse) and forgets its node. Returns false when it was already
    // dead.
    bool retire(std::size_t slot);

    [[nodiscard]] const Node* node(std::size_t slot) const {
        return nodes_[slot];
    }
    [[nodiscard]] std::size_t parent(std::size_t slot) const {
        return parent_[slot];
    }
    void set_parent(std::size_t slot, std::size_t parent) {
        parent_[slot] = parent;
    }
    [[nodiscard]] bool live(std::size_t slot) const {
        return live_[slot] != 0;
    }
    // The serial of the node the slot was captured for: an address can be reused, a serial cannot.
    [[nodiscard]] std::uint32_t serial(std::size_t slot) const {
        return serial_[slot];
    }
    [[nodiscard]] std::vector<std::uint32_t>& children(std::size_t slot) {
        return children_[slot];
    }

    // Scratch marks for reconcile: `next_generation` starts a round, `mark` tags a slot in it.
    std::uint32_t next_generation() {
        return ++generation_;
    }
    [[nodiscard]] std::uint32_t mark(std::size_t slot) const {
        return mark_[slot];
    }
    void set_mark(std::size_t slot, std::uint32_t generation) {
        mark_[slot] = generation;
    }

    // The slot of `node`, or kNone. The node-to-slot index is built on first use: a whole-scene
    // resolve never needs it (the cursor answers the walk and `parent` answers the parent), and
    // inserting every node into a hash map at build time was a quarter of the style stage's samples
    // on the cold frame.
    [[nodiscard]] std::size_t find(const Node* node) const;
    // Like `find`, but a pre-order walk is answered from the cursor with one comparison against a
    // contiguous array, and the hash lookup is only paid when the walk skips or jumps.
    [[nodiscard]] std::size_t of(const Node& node) const;
    // The slot a pre-order walk is expected to ask for next.
    void set_cursor(std::size_t slot) noexcept {
        cursor_ = slot;
    }

private:
    std::vector<const Node*> nodes_;
    std::vector<std::size_t> parent_;
    std::vector<std::uint32_t> serial_;
    std::vector<std::uint8_t> live_;
    std::vector<std::vector<std::uint32_t>> children_;
    std::vector<std::uint32_t> mark_;
    // Retired slots waiting to be reused; `dead_` counts exactly these.
    std::vector<std::uint32_t> free_;
    std::uint32_t generation_ = 0;
    std::size_t dead_ = 0;
    std::size_t cursor_ = 0;
    mutable SlotIndex index_;
    mutable bool index_built_ = false;
};

} // namespace tessera::ui::style
