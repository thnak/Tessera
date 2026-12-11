// SPDX-License-Identifier: MIT

#include "tessera/ui/text/text_paint.hpp"
#include "text_wrap_segments.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::text {

std::size_t codepoint_count(std::string_view text) {
    std::size_t count = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0u) != 0x80u) {
            ++count;
        }
    }
    return count;
}

std::size_t byte_offset(std::string_view text, std::size_t codepoints) {
    std::size_t count = 0;
    std::size_t offset = 0;
    while (offset < text.size() && count < codepoints) {
        ++offset;
        while (offset < text.size() &&
               (static_cast<unsigned char>(text[offset]) & 0xC0u) == 0x80u) {
            ++offset;
        }
        ++count;
    }
    return offset;
}

namespace {

// break-spaces units: the paragraph is preserved verbatim, and every preserved ASCII whitespace
// character becomes its own line unit. CSS puts a break opportunity after every preserved space,
// so a line may start with spaces, end with them, or consist only of them; the greedy fill keeps
// as many spaces as fit and moves the rest to the next line. The CR of a CRLF pair is dropped
// because CSS preprocessing folds it into the segment break and it never advances a line.
std::vector<Segment> break_space_units(std::string_view text, std::size_t begin, std::size_t end) {
    std::vector<Segment> units;
    std::size_t cursor = begin;
    while (cursor < end) {
        if (text[cursor] == '\r') {
            ++cursor;
            continue;
        }
        // ASCII whitespace is one byte and UTF-8 continuation bytes are never ASCII, so a byte
        // walk keeps multi-byte runs intact.
        if (is_collapsible_space(text[cursor])) {
            units.push_back(Segment{cursor, cursor + 1});
            ++cursor;
            continue;
        }
        std::size_t stop = cursor + 1;
        while (stop < end && !is_collapsible_space(text[stop])) {
            ++stop;
        }
        units.push_back(Segment{cursor, stop});
        cursor = stop;
    }
    return units;
}

// `word-break: break-all`: every code point of a unit becomes a unit of its own, so the greedy fill
// may break between any two of them. The wrap measures each unit alone, so the width of such a unit
// is the sum of its code points' advances (no kerning or shaping across the break, which is the
// point of the property). Whitespace units and single code points are kept as they are.
std::vector<Segment> split_for_word_break(std::vector<Segment> units, std::string_view text,
                                          const TextStyle& style) {
    if (style.word_break != WordBreak::BreakAll) {
        return units;
    }
    std::vector<Segment> split;
    split.reserve(units.size());
    for (const Segment& unit : units) {
        std::size_t cursor = unit.core_begin;
        if (unit.core_end - unit.core_begin <= 1) {
            split.push_back(unit);
            continue;
        }
        while (cursor < unit.core_end) {
            std::size_t next = cursor + 1;
            while (next < unit.core_end &&
                   (static_cast<unsigned char>(text[next]) & 0xC0U) == 0x80U) {
                ++next;
            }
            split.push_back(Segment{cursor, next});
            cursor = next;
        }
    }
    return split;
}

} // namespace

std::vector<Segment> paragraph_segments(std::string_view text, std::size_t begin, std::size_t end,
                                        BreakBackend backend, const TextStyle& style) {
    const WhiteSpace mode = style.white_space;
    if (white_space_breaks_after_spaces(mode)) {
        return split_for_word_break(break_space_units(text, begin, end), text, style);
    }
    std::vector<Segment> segments;
    const std::size_t size = end - begin;
    const BreakBoundaries boundaries = line_boundaries(text.substr(begin, size), backend);
    std::size_t previous = begin;
    for (std::size_t index = 1; index < boundaries.offsets.size(); ++index) {
        const std::size_t offset = boundaries.offsets[index];
        const std::size_t at = begin + std::min(offset, size);
        if (at <= previous) {
            continue;
        }
        Segment segment{previous, at};
        // Normal and pre-wrap trim both edges, except under `white-space-collapse: preserve`
        // (issue #1252), which keeps the edges literal. NoWrap never reaches this loop (the caller
        // takes the single-line path) and break-spaces returned above, so the guard documents the
        // contract.
        if (white_space_trims_edges(mode) &&
            style.white_space_collapse != WhiteSpaceCollapse::Preserve) {
            while (segment.core_begin < segment.core_end &&
                   is_collapsible_space(text[segment.core_begin])) {
                ++segment.core_begin;
            }
            while (segment.core_end > segment.core_begin &&
                   is_collapsible_space(text[segment.core_end - 1])) {
                --segment.core_end;
            }
        }
        segments.push_back(segment);
        previous = at;
    }
    return split_for_word_break(std::move(segments), text, style);
}

// Largest legal line-break opportunity at or before `fitting_bytes` inside `run` (0 when the run
// has none). Only segments wider than the constraint need this: a normal segment is already a
// legal line, so this is where a hyphen, CJK ideograph, or ZWSP turns a mid-run hard split into a
// linguistically valid break.
std::size_t legal_chunk_end(std::string_view run, std::size_t fitting_bytes, BreakBackend backend) {
    const BreakBoundaries boundaries = line_boundaries(run, backend);
    std::size_t best = 0;
    for (const EditOffset at : boundaries.offsets) {
        if (at == 0) {
            continue;
        }
        if (at > fitting_bytes) {
            break;
        }
        best = at;
    }
    return best;
}

} // namespace tessera::ui::text
