// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/accessibility/a11y_tree.hpp"

#include <cstddef>
#include <span>

namespace tessera::ui::a11y {

// Table queries over a snapshot, shared by the AT-SPI Table/TableCell interfaces and the UIA
// Grid/Table patterns so both bridges answer from one definition. Every query reads only the
// `TablePosition` the builder wrote and the child lists; none allocates.

// Whether `index` is a `Table` node.
[[nodiscard]] bool is_table(const A11ySnapshot& snapshot, A11yIndex index);
// Whether `index` is a cell the builder placed in a table (`TablePosition::is_cell`).
[[nodiscard]] bool is_table_cell(const A11ySnapshot& snapshot, A11yIndex index);

// The nearest `Table` ancestor of `index`, or kInvalidIndex. A cell inside a nested table belongs
// to the nested one.
[[nodiscard]] A11yIndex containing_table(const A11ySnapshot& snapshot, A11yIndex index);

// The placed cell whose spans cover (`row`, `column`) in `table`, or kInvalidIndex when the slot is
// empty or out of range.
[[nodiscard]] A11yIndex table_cell_at(const A11ySnapshot& snapshot, A11yIndex table, int row,
                                      int column);

enum class HeaderAxis : std::uint8_t {
    Column, // `ColumnHeader` cells (`th`), which label the columns they sit over
    Row,    // `RowHeader` cells (`th scope="row"`), which label the rows they sit beside
};

// Header cells of `table` on `axis`, in row-major order, into `out`; returns how many were
// written (extra headers beyond `out.size()` are dropped). With `item` a placed cell of the table
// only the headers whose column range (Column) or row range (Row) overlaps the item's are listed,
// which is what a screen reader reads when it lands on that cell; with `item == kInvalidIndex`
// every header of the axis is listed.
[[nodiscard]] std::size_t table_headers(const A11ySnapshot& snapshot, A11yIndex table,
                                        HeaderAxis axis, A11yIndex item, std::span<A11yIndex> out);

} // namespace tessera::ui::a11y
