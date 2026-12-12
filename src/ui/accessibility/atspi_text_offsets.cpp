// SPDX-License-Identifier: MIT

#include "atspi_text_offsets.hpp"
#include "edit_grapheme.hpp"

#include <algorithm>

namespace tessera::ui::a11y {
namespace {

using text::edit_detail::count_codepoints;
using text::edit_detail::next_codepoint;

} // namespace

std::int32_t atspi_character_count(std::string_view text) {
    return static_cast<std::int32_t>(count_codepoints(text, text.size()));
}

std::size_t atspi_byte_offset_for_character(std::string_view text, std::int32_t character) {
    // A negative client offset and one past the end both clamp, the way `GetText` clamps its
    // range: the boundary simply refuses to name a position the text does not have.
    const std::int32_t count = atspi_character_count(text);
    const auto wanted = static_cast<std::uint32_t>(std::clamp(character, 0, count));
    std::size_t byte = 0;
    for (std::uint32_t index = 0; index < wanted; ++index) {
        byte = next_codepoint(text, byte);
    }
    return byte;
}

std::int32_t atspi_character_for_byte_offset(std::string_view text, std::size_t byte) {
    // Floors at a split code point: only whole code points that end at or before `byte` count, so
    // the answer is the character index of the code point containing `byte` (or of the end when
    // `byte` is past the text). Walk code point by code point so a mid-code-point offset never
    // counts a partial character or invents one from a continuation byte.
    const std::size_t limit = std::min(byte, text.size());
    std::size_t offset = 0;
    std::int32_t character = 0;
    while (offset < limit) {
        const std::size_t next = next_codepoint(text, offset);
        if (next > limit) {
            break;
        }
        offset = next;
        ++character;
    }
    return character;
}

} // namespace tessera::ui::a11y
