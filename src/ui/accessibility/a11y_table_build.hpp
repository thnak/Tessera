// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/accessibility/a11y_tree.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace tessera::ui::a11y::detail {

// `aria-rowspan="0"` (to the end of the row group) is carried as this value from `fill_node` until
// `place_table` knows the group's extent; no published node keeps it.
inline constexpr std::uint16_t kRowSpanToGroupEnd = 0xFFFF;

[[nodiscard]] bool is_cell_role(Role role);

// Reads `aria-colspan`/`aria-rowspan` into `node.table` with the layout engine's clamps
// (layout/table_span.cpp): columns 1..255, rows 0..127, a malformed value is 1.
void init_cell_spans(A11yNode& node, std::string_view colspan, std::string_view rowspan);

// Places the cells below the `Table` node `table_index` (rows directly, or inside `RowGroup`s) and
// writes the counts on the table and the positions on its cells. Called once the table's subtree
// is complete.
void place_table(std::vector<A11yNode>& nodes, std::size_t table_index);

// Marks every cell that no table placed as not a cell and drops the pending-span sentinel.
void clear_unplaced_cells(std::vector<A11yNode>& nodes);

} // namespace tessera::ui::a11y::detail
