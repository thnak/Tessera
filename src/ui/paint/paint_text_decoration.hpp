// SPDX-License-Identifier: MIT

#pragma once

#include "paint_text.hpp"

#include <cstddef>
#include <optional>

// Caret, selection and IME preedit decoration for an editable text payload, split out of
// `paint_text.cpp` so each file stays within the source-size limit. Internal to the paint
// library. Not installed.
namespace tessera::ui::paint::detail {

// Paints an optional PaintData text run (D9) after the node's background/borders and inside the
// active clip. Precedence: PaintData override > computed style > backend default; node opacity
// multiplies the effective color alpha. NoWrap (default) emits one run; Wrap uses the shared
// text-line-box layout (`text::layout_text`) with the content box width and emits one run per line.
// Caret/selection emission. Paint only consumes byte offsets: it resolves them through the same
// line boxes the wrap path uses. Z-order: selection behind the glyph runs, caret after them. A
// present `selection_text_color` (`::selection { color }`) recolours the glyphs inside the
// selection range; nullopt keeps the plain single-colour emission byte-identical. The caret is
// `caret-color` (auto: the text color) at full alpha, 1 px at device scale 1 and 2 px at
// >= 2; a blink phase below 0.5 hides only the caret, because paint has no timers.
void paint_text_decoration(const PaintData& data, const rhi::Rect& content,
                           const text::TextStyle& text_style, const rhi::Color& text_color,
                           const rhi::Color& selection_color,
                           const std::optional<rhi::Color>& selection_text_color,
                           const rhi::Color& caret_color, const rhi::Color& placeholder_color,
                           bool wrap, PaintTextAlign align,
                           const std::optional<PaintTextAlign>& last_align, PaintSink& sink,
                           PaintStats& stats, const PaintContext& context);

} // namespace tessera::ui::paint::detail
