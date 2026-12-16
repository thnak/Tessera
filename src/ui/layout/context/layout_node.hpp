// SPDX-License-Identifier: MIT
//
// One node of the layout store (ADR-143 section 3.6): the context kind, the resolved layout style,
// the per-node cache, the unrounded layout and the tree links. Slice 2 carries only the style the
// dispatcher itself reads (position, insets, the specified size, the box edges for the containing
// block); the flex, block and grid properties join it with their contexts.

#pragma once

#include "context/context_types.hpp"
#include "context/node_layout_cache.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace tessera::ui::layout::ctx {

enum class Position : std::uint8_t {
    Static,
    Relative, // a containing block for absolute descendants, laid out in flow
    Absolute,
    Fixed, // treated as Absolute (the old engine maps both to the same Yoga mode)
};

struct Edges {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

struct ResolvedStyle {
    Position position = Position::Static;
    Edges margin;
    Edges border;
    Edges padding;
    std::optional<float> inset_left;
    std::optional<float> inset_top;
    std::optional<float> inset_right;
    std::optional<float> inset_bottom;
    std::optional<float> width; // specified definite size, border box
    std::optional<float> height;
};

// The unrounded result of the last `PerformLayout`. `position` is relative to the parent's border
// box. `first_box` and `box_count` are what the box walk needs (relative offsets, see
// layout_retained.hpp); the dispatcher does not touch them.
struct NodeLayout {
    static constexpr std::uint32_t kNoBox = UINT32_MAX;
    Point position;
    Size size;
    Size content_size;
    std::optional<float> first_baseline;
    std::uint32_t first_box = kNoBox;
    std::uint32_t box_count = 0;
};

struct LayoutNode {
    std::uint64_t id = 0;
    std::uint64_t style_digest = 0;
    LayoutNode* parent = nullptr;
    // Every child in layout order, in-flow and absolute alike; contexts reach the in-flow ones
    // through `LayoutTree::in_flow_children`.
    std::vector<LayoutNode*> children;
    ResolvedStyle style;
    NodeLayoutCache cache;
    NodeLayout layout;
    // How many absolute nodes sit below this one whose containing block is this node or an
    // ancestor: the sum, over children, of 1 for an absolute child, 0 for a relative child and the
    // child's own count for a static one. Zero means the dispatcher has nothing to resolve.
    std::uint32_t abs_below = 0;
    ContextKind kind = ContextKind::Leaf;
    // The node's own inputs changed (its cache was cleared, it has not been laid out since).
    bool dirty = true;
    // A descendant is dirty: this node's cached results are stale and are not used until a full
    // layout of the node clears the mark.
    bool child_dirty = false;
    // A hidden node whose subtree already holds the hidden (zero) layout.
    bool zeroed = false;

    [[nodiscard]] bool is_out_of_flow() const noexcept {
        return style.position == Position::Absolute || style.position == Position::Fixed;
    }
    [[nodiscard]] bool is_positioned() const noexcept {
        return style.position != Position::Static;
    }
};

} // namespace tessera::ui::layout::ctx
