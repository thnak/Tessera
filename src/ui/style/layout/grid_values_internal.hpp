// SPDX-License-Identifier: MIT
//
// Lexing helpers the grid value parsers share (docs/specs/grid-v1.md). Internal to src/ui/style:
// `grid_values.cpp` owns the track-size grammar, `grid_template.cpp` the template and line grammar
// and `grid_areas.cpp` the area grid, and all three split and read numbers the same way.

#pragma once

#include "tessera/ui/style/layout/grid_values.hpp"

#include <cstddef>
#include <string_view>
#include <vector>

namespace tessera::ui::style::grid_detail {

// The most tracks any one template or auto-track list may expand to; bounds `repeat()`. The layout
// engine caps the implicit grid at the same count, so a hostile `grid-column: span 100000` can
// neither loop forever nor allocate an unbounded occupancy grid (docs/specs/grid-v1.md
// section 3.3).
constexpr std::size_t kMaxTracks = 1000;

// The largest `grid-column`/`grid-row` line number or `span` the grammar accepts. A span above the
// track count is clamped at layout, so this is only the parse-time ceiling for the integer.
constexpr int kMaxLineValue = 100000;

[[nodiscard]] bool parse_float(std::string_view text, float& value);

// Splits on top-level whitespace, keeping a parenthesised call and a `[line names]` group whole.
[[nodiscard]] std::vector<std::string_view> split_tokens(std::string_view text);

[[nodiscard]] bool parse_length_percentage(std::string_view token, GridTrackSize& out);

// One `<track-size>`: a breadth, `minmax()` or `fit-content()`. Not `repeat()` or line names.
[[nodiscard]] bool parse_track(std::string_view token, GridTrack& out);

// A CSS `<custom-ident>` usable as a line or area name (not `span`, `auto` or `none`).
[[nodiscard]] bool is_grid_ident(std::string_view text);

} // namespace tessera::ui::style::grid_detail
