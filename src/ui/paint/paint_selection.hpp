// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

namespace tessera::ui::paint::detail {

// The fill of a text selection. `::selection { background-color }` (stylesheet-v1 section 6.2)
// decides it when a rule matched the node and declared one; otherwise the engine's own default,
// the text color at 0.35 alpha. `text_color` is the node's resolved text color and `opacity` its
// effective opacity, which multiplies the fill either way. A declared `transparent` paints no
// highlight (alpha 0), which the caller already skips.
[[nodiscard]] rhi::Color selection_fill(bool selecting, const Node& node,
                                        const style::ComputedStyle& style,
                                        const PaintContext& context, const rhi::Color& text_color,
                                        float opacity);

// The caret colour: `caret-color` when it names a colour (`currentColor` is the style's `color`),
// else `auto`, which is `text_color`. `opacity` multiplies a declared colour only: `text_color` has
// it applied already. A declared `transparent` hides the caret (alpha 0, which the caller skips).
[[nodiscard]] rhi::Color caret_fill(const style::ComputedStyle& style, const rhi::Color& text_color,
                                    float opacity);

} // namespace tessera::ui::paint::detail
