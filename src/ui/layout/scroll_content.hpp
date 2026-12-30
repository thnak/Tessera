// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/scene/node.hpp"

namespace tessera::ui::layout {

// Writes a scroll container's content size (scroll-and-gestures-v1 section 2) from the boxes a
// layout produced: its browser "scrollable overflow". `box` is `node`'s own box, an element of
// `result.boxes`. Does nothing for a node that is not a scrolling `Scroll`.
void produce_scroll_content(Node& node, const LayoutResult& result, const LayoutBox& box);

} // namespace tessera::ui::layout
