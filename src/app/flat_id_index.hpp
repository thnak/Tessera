// SPDX-License-Identifier: MIT
//
// A node id to position table for one pass: open addressing over one array, built once from a list
// of ids and read while another list is lined up against it. `align_children` asks it for every
// child of a parent whose child list changed, and a node-based map there cost an allocation per
// retained child. The first position of an id wins, as `emplace` into a map did.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::app {

class FlatIdIndex {
public:
    static constexpr std::size_t kNone = static_cast<std::size_t>(-1);

    explicit FlatIdIndex(std::size_t expected) {
        std::size_t capacity = 8;
        while (capacity < expected * 2) {
            capacity *= 2;
        }
        cells_.resize(capacity);
    }

    // Records `position` for `id` unless the id is already there.
    void insert(std::uint64_t id, std::size_t position) {
        const std::size_t mask = cells_.size() - 1;
        std::size_t at = home(id, mask);
        for (; cells_[at].used; at = (at + 1) & mask) {
            if (cells_[at].id == id) {
                return;
            }
        }
        cells_[at] = Cell{id, static_cast<std::uint32_t>(position), true};
    }
    [[nodiscard]] std::size_t find(std::uint64_t id) const {
        const std::size_t mask = cells_.size() - 1;
        for (std::size_t at = home(id, mask); cells_[at].used; at = (at + 1) & mask) {
            if (cells_[at].id == id) {
                return cells_[at].position;
            }
        }
        return kNone;
    }

private:
    struct Cell {
        std::uint64_t id = 0;
        std::uint32_t position = 0;
        bool used = false;
    };
    [[nodiscard]] static std::size_t home(std::uint64_t id, std::size_t mask) {
        return static_cast<std::size_t>((id * 0x9E3779B97F4A7C15ULL) >> 32) & mask;
    }

    std::vector<Cell> cells_;
};

} // namespace tessera::app
