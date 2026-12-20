// SPDX-License-Identifier: MIT

#include "context/block_context.hpp"
#include "context/flex_internal.hpp"

namespace tessera::ui::layout::ctx {

ContextOutput compute_block(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    // `resolve_style` sets a block box's direction to column, and the parent-fill rules in the
    // sync give its children the block semantics (no shrink, auto-margin fill), so the column-flex
    // core reproduces the old adapter's block layout exactly. Kept as its own entry so a native
    // block algorithm can replace the delegation without moving the dispatch table.
    return flex_detail::compute_flex(tree, node, input);
}

bool can_keep_clean_children(const LayoutNode& node) noexcept {
    return flex_detail::can_keep_clean_children(node);
}

} // namespace tessera::ui::layout::ctx
