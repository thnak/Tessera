// SPDX-License-Identifier: MIT
//
// CSS UI 4 `outline` grammars (issue #1311), shared by the declaration validator, `@supports`, the
// `outline` shorthand and the paint pass so the four never disagree. Lengths are px (or a bare 0),
// the same set the painted border lengths accept; `em`/`rem` are not resolved for painted lengths
// yet and are rejected with a diagnostic rather than painted at the wrong size.

#pragma once

#include <optional>
#include <string_view>

namespace tessera::ui::style {

// `outline-width`: `thin` (1px), `medium` (3px), `thick` (5px) or a non-negative px length.
[[nodiscard]] std::optional<float> parse_outline_width(std::string_view text);

// `outline-offset`: a px length, negative allowed (the outline then overlaps the box).
[[nodiscard]] std::optional<float> parse_outline_offset(std::string_view text);

// `outline-style`: `auto`, `none` or a border line style except `hidden` (CSS UI 4 section 4.1).
[[nodiscard]] bool is_outline_style_keyword(std::string_view text);

// True for every outline style that draws a line. Tessera draws them all as one solid line: a
// dashed or double outline has no primitive to ride on yet, and `auto` is a Tessera-defined solid
// focus ring in the text colour rather than an OS ring.
[[nodiscard]] bool outline_style_paints(std::string_view text);

// `outline-color`: `currentColor` or any colour the colour parser accepts.
[[nodiscard]] bool is_outline_color(std::string_view text);

} // namespace tessera::ui::style
