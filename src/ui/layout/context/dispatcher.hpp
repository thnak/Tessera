// SPDX-License-Identifier: MIT
//
// `compute_child_layout`: the only way any code computes a node (ADR-143 section 3.2). It, and
// only it, answers hidden nodes, consults and fills the per-node cache, selects the context by the
// node's `ContextKind`, and places absolutely positioned children once for every context.

#pragma once

#include "context/layout_tree.hpp"

namespace tessera::ui::layout::ctx {

// Computes `node` for `input`. With `input.mode == PerformLayout` the node's unrounded layout
// size is written and its absolute descendants are resolved; the caller (the parent's context)
// places the node's position. A context lays out only in-flow children and reaches them only
// through this function.
[[nodiscard]] ContextOutput compute_child_layout(LayoutTree& tree, LayoutNode& node,
                                                 const ContextInput& input);

// Places the absolute and fixed nodes whose containing block is `container` (its padding box):
// the ones below it that no positioned node in between claims. Called by the dispatcher after
// `container`'s context returned from `PerformLayout`; public so the test doubles of later slices
// can exercise it directly.
void resolve_absolute_children(LayoutTree& tree, LayoutNode& container);

} // namespace tessera::ui::layout::ctx
