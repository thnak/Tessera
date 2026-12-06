// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace tessera::ui::style {

// Node address to slot, open addressing with linear probing and backward-shift deletion (no
// tombstones). The style tree asks it for a slot every time a walk skips or jumps, which paint's
// culled walk does for every node it visits; a node-based `std::unordered_map` there cost a cache
// miss per lookup and an allocation per insert. Slots are never `kNone`.
class SlotIndex {
public:
    static constexpr std::size_t kNone = static_cast<std::size_t>(-1);

    void reserve(std::size_t entries) {
        std::size_t capacity = 16;
        while (capacity < entries * 2) {
            capacity *= 2;
        }
        if (capacity > cells_.size()) {
            rehash(capacity);
        }
    }
    // Inserts, or overwrites the slot of a key that is already present.
    void set(const Node* key, std::size_t slot) {
        if ((count_ + 1) * 2 > cells_.size()) {
            rehash(cells_.empty() ? 16 : cells_.size() * 2);
        }
        const std::size_t mask = cells_.size() - 1;
        std::size_t at = home(key);
        while (cells_[at].key != nullptr && cells_[at].key != key) {
            at = (at + 1) & mask;
        }
        count_ += cells_[at].key == nullptr ? 1 : 0;
        cells_[at] = Cell{key, slot};
    }
    [[nodiscard]] std::size_t get(const Node* key) const {
        if (cells_.empty()) {
            return kNone;
        }
        const std::size_t mask = cells_.size() - 1;
        for (std::size_t at = home(key); cells_[at].key != nullptr; at = (at + 1) & mask) {
            if (cells_[at].key == key) {
                return cells_[at].value;
            }
        }
        return kNone;
    }
    // Removes `key` only while it still maps to `slot`: an address can have been reused.
    void erase_if(const Node* key, std::size_t slot) {
        if (cells_.empty()) {
            return;
        }
        const std::size_t mask = cells_.size() - 1;
        std::size_t hole = home(key);
        while (cells_[hole].key != nullptr && cells_[hole].key != key) {
            hole = (hole + 1) & mask;
        }
        if (cells_[hole].key == nullptr || cells_[hole].value != slot) {
            return;
        }
        // Shift later members of the probe run back over the hole so lookups never need a marker.
        for (std::size_t next = (hole + 1) & mask; cells_[next].key != nullptr;
             next = (next + 1) & mask) {
            const std::size_t ideal = home(cells_[next].key);
            const bool movable =
                hole <= next ? (ideal <= hole || ideal > next) : (ideal <= hole && ideal > next);
            if (movable) {
                cells_[hole] = cells_[next];
                hole = next;
            }
        }
        cells_[hole] = Cell{};
        --count_;
    }

private:
    struct Cell {
        const Node* key = nullptr;
        std::size_t value = 0;
    };
    [[nodiscard]] std::size_t home(const Node* key) const {
        const std::uint64_t mixed =
            (static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(key)) >> 4) *
            0x9E3779B97F4A7C15ull;
        return static_cast<std::size_t>(mixed >> 32) & (cells_.size() - 1);
    }
    void rehash(std::size_t capacity) {
        std::vector<Cell> old = std::move(cells_);
        cells_.assign(capacity, Cell{});
        count_ = 0;
        for (const Cell& cell : old) {
            if (cell.key != nullptr) {
                set(cell.key, cell.value);
            }
        }
    }
    std::vector<Cell> cells_;
    std::size_t count_ = 0;
};

} // namespace tessera::ui::style
