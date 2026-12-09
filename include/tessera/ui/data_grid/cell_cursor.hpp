// SPDX-License-Identifier: MIT

// Two-dimensional keyboard movement of a data grid (docs/specs/components/DataGrid.md section 5,
// ADR-109). The TSX grid roves focus over the realized cells (`focusGroup="grid"`); this is the
// same movement over the whole result, for a virtualized grid whose target row is not realized yet.
// The caller scrolls the returned row into view and then focuses the cell. No wrap at any edge, as
// in the WAI-ARIA grid pattern: Left and Right stop at the row ends, Up and Down keep the column,
// Home and End are the row ends, Ctrl+Home and Ctrl+End the first and last cell.

#pragma once

#include <cstddef>
#include <cstdint>

namespace tessera::ui::data_grid {

struct CellPos {
    std::size_t row = 0;
    std::size_t column = 0;

    friend constexpr bool operator==(const CellPos&, const CellPos&) noexcept = default;
};

enum class CellKey : std::uint8_t {
    Left,
    Right,
    Up,
    Down,
    Home,
    End,
    CtrlHome,
    CtrlEnd,
    PageUp,
    PageDown,
};

// The cell to move to from `current` in a grid of `rows` by `columns`; `page_rows` is the number of
// rows one viewport page shows (0 counts as 1). A stale `current` is clamped first; an empty grid
// answers {0, 0}.
[[nodiscard]] CellPos move_cell_cursor(CellKey key, CellPos current, std::size_t rows,
                                       std::size_t columns, std::size_t page_rows) noexcept;

} // namespace tessera::ui::data_grid
