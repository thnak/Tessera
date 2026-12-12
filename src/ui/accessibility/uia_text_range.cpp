// SPDX-License-Identifier: MIT
//
// Platform-neutral UI Automation text-range arithmetic: code-point offsets, Move,
// ExpandToEnclosingUnit, CompareEndpoints, and endpoint moves. The Windows COM adapter in
// `uia_com_text.cpp` is a thin wrapper over these functions, so the behavior is tested on every
// platform instead of only on Windows.

#include "atspi_text_offsets.hpp"
#include "tessera/ui/accessibility/uia_text_range.hpp"

#include <algorithm>
#include <cstddef>

namespace tessera::ui::a11y {
namespace {

// ASCII whitespace only: the snapshot text is UTF-8, and treating every non-ASCII code point as
// word content is the honest minimal word segmentation (no Unicode word-break tables yet).
bool is_space(std::string_view text, std::int32_t character) {
    const std::size_t byte = atspi_byte_offset_for_character(text, character);
    if (byte >= text.size()) {
        return true;
    }
    const auto value = static_cast<unsigned char>(text[byte]);
    return value == ' ' || value == '\t' || value == '\n' || value == '\r' || value == '\f' ||
           value == '\v';
}

// The end of the next whitespace-delimited word at or after `character` (one word when the
// position is inside a word, the following word when it is in whitespace).
std::int32_t next_word_end(std::string_view text, std::int32_t character, std::int32_t length) {
    std::int32_t position = character;
    while (position < length && is_space(text, position)) {
        ++position;
    }
    while (position < length && !is_space(text, position)) {
        ++position;
    }
    return position;
}

// The start of the previous whitespace-delimited word at or before `character`.
std::int32_t previous_word_start(std::string_view text, std::int32_t character) {
    std::int32_t position = character;
    while (position > 0 && is_space(text, position - 1)) {
        --position;
    }
    while (position > 0 && !is_space(text, position - 1)) {
        --position;
    }
    return position;
}

std::int32_t clamped_character(std::string_view text, std::int32_t character) {
    return std::clamp(character, 0, uia_text_length(text));
}

} // namespace

std::int32_t uia_text_length(std::string_view text) {
    return atspi_character_count(text);
}

std::string_view uia_text_slice(std::string_view text, std::int32_t start, std::int32_t end) {
    const std::size_t begin = atspi_byte_offset_for_character(text, start);
    const std::size_t stop = std::max(begin, atspi_byte_offset_for_character(text, end));
    return text.substr(begin, stop - begin);
}

UiaTextRange uia_text_range_all(A11yIndex node, std::string_view text) {
    return UiaTextRange{node, 0, uia_text_length(text)};
}

bool uia_selection_range(const A11ySelection& selection, A11yIndex index, const A11yNode& node,
                         std::string_view text, UiaTextRange& out) {
    const A11ySelectionSegment* segment = selection.segment_for(node.id);
    if (segment == nullptr) {
        return false;
    }
    std::int32_t start = 0;
    std::int32_t stop = 0;
    if (!atspi_selection_character_range(text, segment->begin, segment->end, start, stop)) {
        return false;
    }
    out = UiaTextRange{index, start, stop};
    return true;
}

UiaTextRange uia_text_range_move(std::string_view text, UiaTextRange range, UiaTextUnit unit,
                                 std::int32_t count, std::int32_t& moved) {
    moved = 0;
    const std::int32_t length = uia_text_length(text);
    std::int32_t position = clamped_character(text, range.start);
    switch (unit) {
    case UiaTextUnit::Character: {
        const std::int32_t target = clamped_character(text, position + count);
        moved = target - position;
        position = target;
        break;
    }
    case UiaTextUnit::Word:
        for (std::int32_t remaining = count; remaining > 0; --remaining) {
            const std::int32_t next = next_word_end(text, position, length);
            if (next == position) {
                break;
            }
            position = next;
            ++moved;
        }
        for (std::int32_t remaining = count; remaining < 0; ++remaining) {
            const std::int32_t previous = previous_word_start(text, position);
            if (previous == position) {
                break;
            }
            position = previous;
            --moved;
        }
        break;
    case UiaTextUnit::Line:
    case UiaTextUnit::Paragraph:
    case UiaTextUnit::Document:
        // One line/paragraph/document: the whole exposed text.
        if (count > 0 && position < length) {
            position = length;
            moved = 1;
        } else if (count < 0 && position > 0) {
            position = 0;
            moved = -1;
        }
        break;
    case UiaTextUnit::Format:
    case UiaTextUnit::Page:
        break; // not modelled: nothing moves, rather than pretending.
    }
    return UiaTextRange{range.node, position, position};
}

UiaTextRange uia_text_range_expand(std::string_view text, UiaTextRange range, UiaTextUnit unit) {
    const std::int32_t length = uia_text_length(text);
    std::int32_t start = clamped_character(text, std::min(range.start, range.end));
    std::int32_t end = clamped_character(text, std::max(range.start, range.end));
    switch (unit) {
    case UiaTextUnit::Character:
        if (start == end && start < length) {
            end = start + 1;
        }
        break;
    case UiaTextUnit::Word:
        while (start > 0 && !is_space(text, start - 1)) {
            --start;
        }
        while (end < length && !is_space(text, end)) {
            ++end;
        }
        break;
    case UiaTextUnit::Line:
    case UiaTextUnit::Paragraph:
    case UiaTextUnit::Document:
        start = 0;
        end = length;
        break;
    case UiaTextUnit::Format:
    case UiaTextUnit::Page:
        break; // not modelled.
    }
    return UiaTextRange{range.node, start, end};
}

std::int32_t uia_text_range_compare(std::string_view text, const UiaTextRange& first,
                                    UiaTextEndpoint first_endpoint, const UiaTextRange& second,
                                    UiaTextEndpoint second_endpoint) {
    if (first.node != second.node) {
        // Pre-order index is the document order this snapshot has; offsets in different nodes are
        // not otherwise comparable without the whole document text.
        return first.node < second.node ? -1 : 1;
    }
    const std::int32_t first_offset =
        first_endpoint == UiaTextEndpoint::Start ? first.start : first.end;
    const std::int32_t second_offset =
        second_endpoint == UiaTextEndpoint::Start ? second.start : second.end;
    const std::int32_t left = clamped_character(text, first_offset);
    const std::int32_t right = clamped_character(text, second_offset);
    if (left < right) {
        return -1;
    }
    return left > right ? 1 : 0;
}

std::int32_t uia_text_range_move_endpoint(std::string_view text, UiaTextRange& range,
                                          UiaTextEndpoint endpoint, UiaTextUnit unit,
                                          std::int32_t count) {
    const std::int32_t length = uia_text_length(text);
    std::int32_t& offset = endpoint == UiaTextEndpoint::Start ? range.start : range.end;
    const std::int32_t before = offset;
    switch (unit) {
    case UiaTextUnit::Character:
        offset = clamped_character(text, offset + count);
        break;
    case UiaTextUnit::Word:
        for (std::int32_t remaining = count; remaining > 0; --remaining) {
            const std::int32_t next = next_word_end(text, offset, length);
            if (next == offset) {
                break;
            }
            offset = next;
        }
        for (std::int32_t remaining = count; remaining < 0; ++remaining) {
            const std::int32_t previous = previous_word_start(text, offset);
            if (previous == offset) {
                break;
            }
            offset = previous;
        }
        break;
    case UiaTextUnit::Line:
    case UiaTextUnit::Paragraph:
    case UiaTextUnit::Document:
        if (count > 0) {
            offset = length;
        } else if (count < 0) {
            offset = 0;
        }
        break;
    case UiaTextUnit::Format:
    case UiaTextUnit::Page:
        return 0;
    }
    // An endpoint never crosses the other one: a crossing collapses the range.
    if (endpoint == UiaTextEndpoint::Start) {
        offset = std::min(offset, range.end);
    } else {
        offset = std::max(offset, range.start);
    }
    return offset - before;
}

void uia_text_range_move_endpoint_to(std::string_view text, UiaTextRange& range,
                                     UiaTextEndpoint endpoint, const UiaTextRange& target,
                                     UiaTextEndpoint target_endpoint) {
    if (target.node != range.node) {
        return;
    }
    const std::int32_t value = clamped_character(
        text, target_endpoint == UiaTextEndpoint::Start ? target.start : target.end);
    if (endpoint == UiaTextEndpoint::Start) {
        range.start = std::min(value, range.end);
    } else {
        range.end = std::max(value, range.start);
    }
}

} // namespace tessera::ui::a11y
