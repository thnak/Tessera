// SPDX-License-Identifier: MIT

#include "tessera/ui/data_grid/cell_cursor.hpp"

#include <algorithm>

namespace tessera::ui::data_grid {

CellPos move_cell_cursor(CellKey key, CellPos current, std::size_t rows, std::size_t columns,
                         std::size_t page_rows) noexcept {
    if (rows == 0 || columns == 0) {
        return {};
    }
    const std::size_t last_row = rows - 1;
    const std::size_t last_column = columns - 1;
    CellPos at{std::min(current.row, last_row), std::min(current.column, last_column)};
    const std::size_t page = std::max<std::size_t>(page_rows, 1);
    switch (key) {
    case CellKey::Left:
        at.column = at.column == 0 ? 0 : at.column - 1;
        break;
    case CellKey::Right:
        at.column = std::min(at.column + 1, last_column);
        break;
    case CellKey::Up:
        at.row = at.row == 0 ? 0 : at.row - 1;
        break;
    case CellKey::Down:
        at.row = std::min(at.row + 1, last_row);
        break;
    case CellKey::Home:
        at.column = 0;
        break;
    case CellKey::End:
        at.column = last_column;
        break;
    case CellKey::CtrlHome:
        at = {0, 0};
        break;
    case CellKey::CtrlEnd:
        at = {last_row, last_column};
        break;
    case CellKey::PageUp:
        at.row = at.row < page ? 0 : at.row - page;
        break;
    case CellKey::PageDown:
        at.row = std::min(at.row + page, last_row);
        break;
    }
    return at;
}

} // namespace tessera::ui::data_grid
