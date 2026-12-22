// SPDX-License-Identifier: MIT

#pragma once

#include "paint_frame.hpp"
#include "paint_properties.hpp"
#include "paint_table_borders.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

namespace tessera::ui::paint::detail {

// The two pieces of a node's own emission that need no traversal state (split out of
// paint_pass.cpp, which keeps the recursion). Both are emitted by `paint_node` in paint order: the
// glass backdrop first, then the box visuals.
void paint_backdrop(const style::ComputedStyle& style, const rhi::Rect& rect, const Frame& frame,
                    float opacity, const PaintContext& context, PaintSink& sink, PaintStats& stats);

// `cull` trims a long dashed border (paint_dashed_borders); true means it did, and the emission
// must not be recorded for replay under another cull rect.
[[nodiscard]] bool paint_box_and_border(const Node& node, const style::ComputedStyle& style,
                                        const rhi::Rect& rect, const Frame& frame, float opacity,
                                        const rhi::Color& current, float device_scale,
                                        PaintSink& sink, PaintStats& stats, bool reduce_effects,
                                        BackgroundLayerCache* layer_cache, const rhi::Rect* cull);

} // namespace tessera::ui::paint::detail
