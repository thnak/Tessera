// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::ui::style {

// What a style-to-scene sync last applied for each node: the very style (by identity, see
// `ComputedStyle::identity`) and the box it was resolved against. A node whose restyle kept its
// entries - which the style tree's memo guarantees for a node outside every restyled subtree -
// and whose box did not move needs no second pass, so a sync costs one lookup per unchanged node
// instead of re-deriving what it already applied (issue #711). Bracket one walk with `begin` and
// `sweep`; an entry the walk did not touch (a removed or hidden node) is dropped.
//
// A scoped walk cannot sweep (it sees only the restyled subtrees), so rows a virtual list has
// destroyed would stay, each pinning its old style. The table therefore drops entries no walk has
// touched for `kKeptWalks` before it grows: it is a cache, and a dropped entry costs one re-apply.
class SyncMemo {
public:
    static constexpr std::uint64_t kKeptWalks = 64;

    // Cells in the table (diagnostics and tests).
    [[nodiscard]] std::size_t capacity() const {
        return cells_.size();
    }

    void begin() {
        ++generation_;
        touched_ = 0;
    }

    // True when `id` was last applied with exactly this style and box; marks it seen.
    [[nodiscard]] bool hit(NodeId id, const ComputedStyle& style, float width = 0.0f,
                           float height = 0.0f) {
        Cell* const found = find(id);
        if (found == nullptr || !style.has_identity(found->entry.style) ||
            found->entry.width != width || found->entry.height != height) {
            return false;
        }
        touch(found->entry);
        return true;
    }

    void put(NodeId id, const ComputedStyle& style, float width = 0.0f, float height = 0.0f) {
        Cell* cell = find(id);
        if (cell == nullptr) {
            cell = insert(id);
            ++touched_;
        } else if (cell->entry.generation != generation_) {
            ++touched_;
        }
        cell->entry = Entry{style.identity(), width, height, generation_};
    }

    void sweep() {
        // Every entry carries this walk's generation: nothing is stale, so the scan (a pass over
        // every cell of the table) has nothing to drop.
        if (touched_ == size_) {
            return;
        }
        drop_older_than(generation_);
    }

    void clear() {
        cells_.clear();
        size_ = 0;
        touched_ = 0;
    }

private:
    struct Entry {
        std::shared_ptr<const void> style;
        float width = 0.0f;
        float height = 0.0f;
        // Zero marks an empty cell: `begin` runs before any `put`, so a live entry is never zero.
        std::uint64_t generation = 0;
    };
    struct Cell {
        NodeId id = 0;
        Entry entry;
    };
    void drop_older_than(std::uint64_t oldest_kept) {
        // Drop the stale entries in place. The scan starts just after an empty cell, so every probe
        // run is met from its first member and the backward shift of an erase only ever moves
        // members that are still to be looked at. (A rebuild into a second table kept a whole extra
        // copy of the table alive, which on a 16 000-node scene was megabytes.)
        const std::size_t mask = cells_.size() - 1;
        std::size_t start = 0;
        while (cells_[start].entry.generation != 0) {
            ++start;
        }
        for (std::size_t step = 1; step <= cells_.size(); ++step) {
            const std::size_t at = (start + step) & mask;
            while (cells_[at].entry.generation != 0 && cells_[at].entry.generation < oldest_kept) {
                erase_at(at);
            }
        }
    }
    void touch(Entry& entry) {
        if (entry.generation != generation_) {
            entry.generation = generation_;
            ++touched_;
        }
    }
    [[nodiscard]] static std::size_t home(NodeId id, std::size_t mask) {
        const std::uint64_t mixed = id * 0x9E3779B97F4A7C15ULL;
        return static_cast<std::size_t>(mixed >> 32) & mask;
    }
    // Removes the member at `hole` and shifts later members of its probe run back over it, so a
    // lookup never needs a tombstone.
    void erase_at(std::size_t hole) {
        const std::size_t mask = cells_.size() - 1;
        --size_;
        for (std::size_t next = (hole + 1) & mask; cells_[next].entry.generation != 0;
             next = (next + 1) & mask) {
            const std::size_t ideal = home(cells_[next].id, mask);
            const bool movable =
                hole <= next ? (ideal <= hole || ideal > next) : (ideal <= hole && ideal > next);
            if (movable) {
                cells_[hole] = std::move(cells_[next]);
                hole = next;
            }
        }
        cells_[hole] = Cell{};
    }
    [[nodiscard]] Cell* find(NodeId id) {
        if (cells_.empty()) {
            return nullptr;
        }
        const std::size_t mask = cells_.size() - 1;
        for (std::size_t at = home(id, mask); cells_[at].entry.generation != 0;
             at = (at + 1) & mask) {
            if (cells_[at].id == id) {
                return &cells_[at];
            }
        }
        return nullptr;
    }
    // Claims an empty cell for `id` (known to be absent) and returns it; the entry is the caller's
    // to fill with a non-zero generation.
    Cell* insert(NodeId id) {
        // At most three quarters full: a table of 16 000 nodes is 32 768 cells, not 65 536.
        if ((size_ + 1) * 4 > cells_.size() * 3) {
            if (generation_ > kKeptWalks && !cells_.empty()) {
                drop_older_than(generation_ - kKeptWalks);
            }
            // Grow unless that freed enough room to be worth another pass later.
            if ((size_ + 1) * 2 > cells_.size()) {
                grow();
            }
        }
        const std::size_t mask = cells_.size() - 1;
        std::size_t at = home(id, mask);
        while (cells_[at].entry.generation != 0) {
            at = (at + 1) & mask;
        }
        cells_[at].id = id;
        // Held until the caller stores the real entry, so a probe never sees the cell as empty.
        cells_[at].entry.generation = generation_;
        ++size_;
        return &cells_[at];
    }
    void grow() {
        std::vector<Cell> old(cells_.empty() ? 16 : cells_.size() * 2);
        old.swap(cells_);
        const std::size_t mask = cells_.size() - 1;
        for (Cell& cell : old) {
            if (cell.entry.generation != 0) {
                std::size_t at = home(cell.id, mask);
                while (cells_[at].entry.generation != 0) {
                    at = (at + 1) & mask;
                }
                cells_[at] = std::move(cell);
            }
        }
    }

    std::vector<Cell> cells_;
    std::size_t size_ = 0;
    std::uint64_t generation_ = 1; // never zero: zero marks an empty cell
    // Entries stamped with `generation_` since `begin`.
    std::size_t touched_ = 0;
};

} // namespace tessera::ui::style
