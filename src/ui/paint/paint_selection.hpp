// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <optional>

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

// The foreground colour of selected text: `::selection { color }` resolved against the element's
// own colour, when a matched rule declares a colour different from the element's own; else nullopt
// (the caller keeps the element colour and the plain emission). Unlike `selection_fill` there is no
// engine default for the foreground: undeclared, `currentColor` and an element-colour declaration
// all mean "paint the glyphs exactly as unselected" (`color` is inherited, so the pseudo style
// holds the element colour itself and only the resolved-value comparison can tell a declaration
// apart). A declared colour gets the element opacity, which `text_color` already carries.
[[nodiscard]] std::optional<rhi::Color>
selection_text_color(const Node& node, const style::ComputedStyle& style,
                     const PaintContext& context, const rhi::Color& text_color, float opacity);

// The colour of a shown placeholder: `::placeholder`'s `color` and `opacity`. The user-agent sheet
// gives every field Chrome's `#757575`; without it (a hand-built style), the element's text colour
// is faded to the same grey on white. `text_color` has the element opacity applied; `opacity`
// multiplies the pseudo-element's colour.
[[nodiscard]] rhi::Color placeholder_fill(const Node& node, const style::ComputedStyle& style,
                                          const PaintContext& context, const rhi::Color& text_color,
                                          float opacity);

// The caret colour: `caret-color` when it names a colour (`currentColor` is the style's `color`),
// else `auto`, which is `text_color`. `opacity` multiplies a declared colour only: `text_color` has
// it applied already. A declared `transparent` hides the caret (alpha 0, which the caller skips).
[[nodiscard]] rhi::Color caret_fill(const style::ComputedStyle& style, const rhi::Color& text_color,
                                    float opacity);

} // namespace tessera::ui::paint::detail
