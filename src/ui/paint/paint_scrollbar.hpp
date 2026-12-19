// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

// The overlay scrollbar thumb (docs/specs/interaction-defaults-v1.md section 7.4). Internal to the
// paint library. Not installed.
namespace tessera::ui::paint::detail {

// Paints the thumb of each axis of a scroll container at its current opacity, over the node's
// children and inside its scroll clip. `rect` is the node's border box in the painted frame; the
// thumb is not offset by the scroll position (it is an overlay, not content). Nothing is emitted
// while the thumb is hidden, so an idle scroller costs one load.
void paint_scrollbars(const Node& node, const rhi::Rect& rect, float opacity, PaintSink& sink,
                      PaintStats& stats);

} // namespace tessera::ui::paint::detail
