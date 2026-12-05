// SPDX-License-Identifier: MIT
//
// The process-wide side table behind `Node::wide_children` (include/tessera/ui/scene/
// wide_children.hpp). Keyed by the parent's address; `Node` creates an entry when it reaches
// `kWideChildren` children and erases it when it drops below that or is destroyed. Only the map
// is guarded: an entry is touched by the thread that owns its scene.

#pragma once

#include "tessera/ui/scene/wide_children.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui::wide {

struct WideEntry {
    std::vector<std::uint32_t> dirty;  // sorted, unique child positions
    std::vector<std::uint32_t> pinned; // sorted positions of children with no bounded box
    std::vector<float> y_min;
    std::vector<float> y_max;
    std::uint32_t hint = 0; // last position looked up, so ascending marks stay O(1)

    void clear_y() noexcept {
        pinned.clear();
        y_min.clear();
        y_max.clear();
    }
};

// Most children a parent may pin before its vertical index is not worth keeping.
inline constexpr std::size_t kMaxPinnedChildren = 64;

[[nodiscard]] WideEntry* wide_find(const Node* parent);
// Creates (or replaces) the entry; `dirty` must be sorted and unique.
WideEntry& wide_reset(const Node* parent, std::vector<std::uint32_t> dirty);
void wide_erase(const Node* parent);
void wide_add_dirty(WideEntry& entry, std::uint32_t position);
// A child was inserted at `at`: later positions move up by one.
void wide_shift_insert(WideEntry& entry, std::uint32_t at);
// The child at `at` was removed: it leaves the list and later positions move down by one.
void wide_shift_remove(WideEntry& entry, std::uint32_t at);

} // namespace tessera::ui::wide
