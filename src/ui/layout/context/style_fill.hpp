// SPDX-License-Identifier: MIT
//
// The parent-fill rules of the formatting-context layer (ADR-143 slice 4): how a parent sizes a
// child's inline axis. They mirror `layout_block_fill.cpp` / `layout_style.cpp`, where the rules
// were applied to the child's old engine node while the tree was built.

#pragma once

#include "context/resolved_style.hpp"
#include "context/style_resolve.hpp"

#include <cstdint>

namespace tessera::ui::layout::ctx {

// A parent's child-sizing rule: `Block` is the `display: block` fill (the block-fill rules),
// `FlexColumn` a column flex container with `align-items: stretch` (issue #1028). Anything else
// leaves the child's own sizing untouched.
enum class ParentFill : std::uint8_t { None, Block, FlexColumn };

// Classifies a node's children from the node's own display kind and resolved style, after
// `resolve_style` ran on it.
[[nodiscard]] ParentFill parent_fill_of(DisplayKind display, const ResolvedStyle& parent) noexcept;

// Applies the rules `fill` implies to a child, after `resolve_style` ran on it. A block child with
// `width: auto` and an auto side margin fills its container (capped by `max-width`, the rest going
// to the auto margins), a block child never shrinks on the block axis, and size containment's zero
// width is undone where the parent stretches.
void apply_parent_fill(ResolvedStyle& child, ParentFill fill) noexcept;

} // namespace tessera::ui::layout::ctx
