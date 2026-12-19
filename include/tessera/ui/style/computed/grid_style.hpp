// SPDX-License-Identifier: MIT
//
// The parsed grid values of a computed style, cached in the style's derived slot (ADR-086 slice
// 86f). Grid grammars stay text in the computed style (their tokens are open-ended lists), so the
// style reads and parses them once per shared style rather than once per layout pass; the layout
// engine reads the parsed struct.

#pragma once

#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"

namespace tessera::ui::style {

struct GridParsedStyle {
    GridTemplate columns;
    GridTemplate rows;
    GridTemplate auto_columns;
    GridTemplate auto_rows;
    GridAreas areas;
    GridAutoFlow auto_flow;
    GridLine column;
    GridLine row;
};

// The parsed grid properties of `style`, built on first use and shared by copies of the style.
[[nodiscard]] const GridParsedStyle& grid_parsed_style(const ComputedStyle& style);

} // namespace tessera::ui::style
