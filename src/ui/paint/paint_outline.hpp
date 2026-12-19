// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

// CSS `outline` (issue #1311). Internal to the paint library. Not installed.
namespace tessera::ui::paint::detail {

// True when the style declares an `outline-style` that draws. A flag read from the style's cached
// parse, so the common node (no outline) pays one load.
[[nodiscard]] bool has_outline(const style::ComputedStyle& style);

// How far the outline reaches beyond the border box on every side (width + offset, never below 0),
// px in local box space; 0 without an outline. Feeds `Node::PaintOutsets` so damage and culling
// cover it.
[[nodiscard]] float outline_reach(const style::ComputedStyle& style);

// Paints the outline of `rect` (the border box): a ring `outline-width` wide whose inner edge sits
// `outline-offset` outside the border box, following the box's uniform `border-radius`. Every
// drawing style paints one solid line (outline_style_paints). The pass calls this after the
// children, so the outline lies over the node's content, as in CSS.
void paint_outline(const style::ComputedStyle& style, const rhi::Rect& rect, float opacity,
                   float device_scale, PaintSink& sink, PaintStats& stats);

} // namespace tessera::ui::paint::detail
