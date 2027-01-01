// SPDX-License-Identifier: MIT

#pragma once

#include "paint_frame.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

namespace tessera::ui::paint::detail {

// The box background in paint order: colour, then the `background-image` (one `url()` asset or a
// gradient list).
void paint_box_background(const Node& node, const style::ComputedStyle& style,
                          const rhi::Rect& rect, const Frame& frame, float opacity,
                          const rhi::Color& current, PaintSink& sink, PaintStats& stats,
                          BackgroundLayerCache* cache);

// `background-clip: text`: the same background in its own layer, masked by the coverage of the
// node's own glyphs (inline spans included; children, decorations and borders are not part of the
// shape). A sink without layers, or without layer masks, paints the background unclipped.
void paint_text_clipped_background(const Node& node, const style::ComputedStyle& style,
                                   const rhi::Rect& rect, const Frame& frame, float opacity,
                                   const rhi::Color& current, const PaintContext& context,
                                   PaintSink& sink, PaintStats& stats);

} // namespace tessera::ui::paint::detail
