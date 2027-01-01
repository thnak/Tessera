// SPDX-License-Identifier: MIT

#pragma once

#include "paint_frame.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

#include <string_view>

namespace tessera::ui::paint::detail {

// Draws the `url()` image `asset` in the positioning area `area`, for a background or a mask.
// `cover`, `contain` and `auto` draw it once (its size is only known to the sink, so `auto` does
// not tile); a px or % size tiles as a gradient layer does. Counts the draws in `stats.images` and
// returns true when the repeat was cut at the tile limit.
bool emit_url_image(std::string_view asset, const rhi::Rect& area, const style::LayerSize& size,
                    const style::LayerPosition& position, const style::LayerRepeat& repeat,
                    float opacity, PaintSink& sink, PaintStats& stats);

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
