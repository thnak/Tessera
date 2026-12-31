// SPDX-License-Identifier: MIT
//
// The min-content width of a node: how narrow it can get before a word breaks. A flex row reads it
// for the automatic minimum size of its items (CSS Flexbox 1 section 4.5), see
// docs/design/layout.md.

#pragma once

#include "context/layout_tree.hpp"

namespace tessera::ui::layout::ctx {

// Border-box min-content width of `node`'s content, ignoring the node's own width, `min-width` and
// `max-width`. A lower bound: a grid or table counts its widest child only, and a box that clips
// (`overflow` other than `visible`) counts just its padding and border. Cached on the node until it
// or a descendant is invalidated.
[[nodiscard]] float min_content_width(LayoutTree& tree, LayoutNode& node);

} // namespace tessera::ui::layout::ctx
