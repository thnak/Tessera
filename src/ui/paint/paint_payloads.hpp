// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"

namespace tessera::ui::paint::detail {

// The node's content payloads in their fixed order: the embedded vector, the raster image, then the
// owner's NodePaintHook content (issue #1112). All three sit after the node's background/borders
// and inside its active clip, before its children.
void paint_node_payloads(const Node& node, const style::ComputedStyle& style,
                         const rhi::Rect& border_box, float opacity, const PaintContext& context,
                         PaintSink& sink, PaintStats& stats);

} // namespace tessera::ui::paint::detail
