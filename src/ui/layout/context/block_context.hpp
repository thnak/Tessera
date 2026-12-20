// SPDX-License-Identifier: MIT
//
// The block context (ADR-143 slice 4): `display: block` children stack vertically, in the parent's
// inline direction, with the block-fill rules applied to each child during the retained sync.
// Today's engine maps block to a column flex container, and the parity gate requires byte-identical
// boxes, so the context shares the flex core rather than re-deriving the stack: the differences a
// block container has (no shrink, `margin: 0 auto` fill, `align-self: -tessera-inline`) live in
// `style_fill.cpp`, exactly where the old adapter wrote them onto the child's old engine node.

#pragma once

#include "context/layout_tree.hpp"

namespace tessera::ui::layout::ctx {

[[nodiscard]] ContextOutput compute_block(LayoutTree& tree, LayoutNode& node,
                                          const ContextInput& input);

// A block container can keep its cached result when a dirty child's size is stable under the same
// rule as a column flex container: no wrap, no percentages, and (the axis being column) no
// baseline alignment. The dispatcher walks through `display: contents` hosts either way.
[[nodiscard]] bool can_keep_clean_children(const LayoutNode& node) noexcept;

} // namespace tessera::ui::layout::ctx
