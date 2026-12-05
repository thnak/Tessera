// SPDX-License-Identifier: MIT
//
// The line units of the greedy wrap (docs/design/text.md section 6), split out of text_wrap.cpp:
// UAX #14 segments, the break-spaces and `word-break: break-all` unit rules, and the legal break
// inside an over-long unit.

#pragma once

#include "tessera/ui/text/text_measure.hpp"
#include "text_breaks.hpp"

#include <cstddef>
#include <string_view>
#include <vector>

namespace tessera::ui::text {

// One line unit the greedy wrap places as a whole. `core_begin`/`core_end` exclude the trailing and
// leading whitespace the mode trims; a whitespace-only unit has core_begin == core_end.
struct Segment {
    std::size_t core_begin = 0;
    std::size_t core_end = 0;
};

[[nodiscard]] std::size_t codepoint_count(std::string_view text);
[[nodiscard]] std::size_t byte_offset(std::string_view text, std::size_t codepoints);

// The units of the paragraph [begin, end) of `text` under the style's white-space mode and
// word-break: `break-all` turns every code point of a unit into a unit of its own.
[[nodiscard]] std::vector<Segment> paragraph_segments(std::string_view text, std::size_t begin,
                                                      std::size_t end, BreakBackend backend,
                                                      const TextStyle& style);

[[nodiscard]] std::size_t legal_chunk_end(std::string_view run, std::size_t fitting_bytes,
                                          BreakBackend backend);

} // namespace tessera::ui::text
