// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

// A scene node with many children (a table body, a long list) keeps a side table so the per-frame
// passes stop reading every child. Without it a hover that dirties one of 3,000 rows still made the
// dirty collect, the dirty clear, the summary refresh and the paint walk each read all 3,000 child
// nodes (about three cache lines per node, most of the LLC misses of such a frame).
//
// The table lives outside `Node` (the node is byte-budgeted; docs/design/performance.md) and only
// exists for a parent with at least `kWideChildren` children. It holds two things:
//
//   - `dirty`: the sorted positions of the children whose `subtree_dirty()` may be non-Clean. A
//     child that is not listed is Clean. The list is a superset: a child that was cleaned stays
//     listed until the next pass over it compacts the list.
//   - `y_min`/`y_max`: the vertical extent of every child's painted box in this node's content
//     space, filled by `subtree_paint_bounds()` only when the children are ordered (both columns
//     non-decreasing), unrotated, unstacked (no z-index) and rendered. Empty otherwise. The paint
//     pass binary-searches it for the children that can reach the cull rectangle. A child that
//     cannot be bounded (`pinned`) keeps a placeholder row and is visited on every frame.
//
// The view is borrowed from the table and valid until the next mutation of the parent.
namespace tessera::ui {

class Node;

inline constexpr std::size_t kWideChildren = 64;

struct WideChildren {
    std::span<const std::uint32_t> dirty;
    // Sorted positions of the children whose box cannot be bounded: always visited, never culled.
    std::span<const std::uint32_t> pinned;
    std::span<const float> y_min;
    std::span<const float> y_max;

    [[nodiscard]] bool has_y_index() const noexcept {
        return !y_min.empty() && y_min.size() == y_max.size();
    }
};

namespace wide {
struct WideEntry;
} // namespace wide

} // namespace tessera::ui
