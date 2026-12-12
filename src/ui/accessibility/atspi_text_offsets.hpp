// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string_view>

// Internal AT-SPI2 text-offset conversion (docs/specs/accessibility-v1.md section 12.1). Not
// installed.
namespace tessera::ui::a11y {

// AT-SPI2 counts Unicode code points: `GetCharacterCount` is the number of code points in the
// node's text, not its UTF-8 byte length, not its UTF-16 length, and not its grapheme-cluster
// count (a combining mark is a character of its own). The snapshot stores plain UTF-8 with no
// caret/selection run yet, so this module is the whole conversion: every Text-interface offset
// goes through here instead of using a byte position as if it were a character position.
[[nodiscard]] std::int32_t atspi_character_count(std::string_view text);

// The byte offset of the code point at character offset `character`, clamped to
// `[0, character_count]`. A character offset past the end names the end of the text.
[[nodiscard]] std::size_t atspi_byte_offset_for_character(std::string_view text,
                                                          std::int32_t character);

// How many whole code points precede byte offset `byte`: a byte offset in the middle of a code
// point counts only the code points that end at or before it, so it floors to the boundary at
// the start of that code point (the same direction `edit_detail::prev_codepoint` snaps). A byte
// offset past the end counts every code point.
[[nodiscard]] std::int32_t atspi_character_for_byte_offset(std::string_view text, std::size_t byte);

} // namespace tessera::ui::a11y
