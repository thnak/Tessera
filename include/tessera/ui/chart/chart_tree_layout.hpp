// SPDX-License-Identifier: MIT
//
// Tidy tree layout of TreeChart (docs/design/chart-companion-types.md section 3): the
// Reingold-Tilford drawing rules (centred parents, no overlap, mirror symmetry, identical subtrees
// drawn identically) evaluated with subtree contours and threads so the cost is linear in the node
// count, in four directions, with per-node sizes, sibling and level gaps and collapsed subtrees.
// Pure geometry on flat arrays: iterative everywhere (a 10,000 deep chain needs no recursion),
// deterministic, no scene, no allocation beyond the result and a few node-sized scratch arrays.
//
// Input is a parent array (parent[i] is the index of node i's parent, kTreeNoParent for the single
// root); siblings keep index order. 'breadth' below is the axis along a level (x for top-to-bottom
// trees) and 'depth' the axis along the levels (y). Every node of one level shares a depth band as
// thick as its largest node; a node is centred in its band.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::chart {

enum class TreeDirection : std::uint8_t { TopToBottom, BottomToTop, LeftToRight, RightToLeft };

inline constexpr std::int32_t kTreeNoParent = -1;

struct TreeNodeSize {
    float width = 0.0f;
    float height = 0.0f;
};

struct TreeLayoutOptions {
    TreeDirection direction = TreeDirection::TopToBottom;
    // Minimum gap between two neighbouring nodes of one level, siblings or not.
    float sibling_gap = 16.0f;
    // Gap between the depth bands of consecutive levels.
    float level_gap = 48.0f;
};

enum class TreeLayoutStatus : std::uint8_t {
    Ok,
    Empty,        // no nodes
    SizeMismatch, // sizes or collapsed flags do not match the node count
    BadParent,    // a parent index outside the array or equal to the node itself
    NoRoot,       // every node has a parent
    MultipleRoots,
    Unreachable // a cycle: a node the root does not reach
};

struct TreeLayoutResult {
    TreeLayoutStatus status = TreeLayoutStatus::Empty;
    std::size_t root = 0;
    // One rect per input node, top-left origin, the layout bounds start at (0, 0). A node hidden by
    // a collapsed ancestor sits centred on its nearest visible ancestor (its own size), so an
    // expand or collapse tween has a start and end for every node.
    std::vector<rendering::rhi::Rect> rects;
    std::vector<std::uint8_t> visible; // 0 for a node under a collapsed ancestor
    std::vector<std::uint32_t> level;  // depth in the tree, root 0
    rendering::rhi::Rect bounds;       // union of the visible rects
    std::size_t visible_count = 0;

    [[nodiscard]] bool ok() const noexcept {
        return status == TreeLayoutStatus::Ok;
    }
};

// 'collapsed' may be empty (nothing collapsed); otherwise it has one flag per node and a collapsed
// node is drawn as a leaf. Non-finite or negative sizes and gaps count as zero.
[[nodiscard]] TreeLayoutResult layout_tree(std::span<const std::int32_t> parents,
                                           std::span<const TreeNodeSize> sizes,
                                           std::span<const std::uint8_t> collapsed,
                                           const TreeLayoutOptions& options = {});

} // namespace tessera::ui::chart
