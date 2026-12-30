// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/selector/selector.hpp"

namespace tessera::ui::style {

// Whether a node's match depends only on the node itself and its ancestors. A sibling combinator,
// `:has()` and the structural pseudo-classes read other nodes, so a change to one node can restyle
// a node outside its subtree; a sheet with none of them can restyle just the changed subtrees
// (issue #711).
// True for the exact form `:has(:focus-visible)`, which is answered from the node's own
// `FocusVisibleWithin` bit, so it is as local as `:focus-within`.
[[nodiscard]] bool is_focus_visible_within(const PseudoClass& pseudo);

[[nodiscard]] bool selector_is_subtree_local(const ComplexSelector& selector);
[[nodiscard]] bool selector_list_is_subtree_local(const SelectorList& list);

} // namespace tessera::ui::style
