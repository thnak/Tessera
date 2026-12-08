// SPDX-License-Identifier: MIT

// Keyboard row movement of a data grid (docs/specs/components/DataGrid.md section 5, ADR-109). The
// TSX grid roves focus over the realized rows (`focusGroup="vertical"`: Up, Down, Home, End); this
// is the same movement over the whole result, for a virtualized grid whose target row is not
// realized yet and for Page Up and Page Down, which a focus group does not have. The caller scrolls
// the returned row into view (`scroll-to-key`) and then focuses it. No wrap at either end, as in
// the WAI-ARIA grid pattern.

#pragma once

#include <cstddef>
#include <cstdint>

namespace tessera::ui::data_grid {

enum class NavKey : std::uint8_t {
    Up,
    Down,
    Home,
    End,
    PageUp,
    PageDown,
};

// The row to move to from `current` among `count` rows; `page_rows` is the number of rows one
// page of the viewport shows (0 counts as 1). Returns 0 for an empty grid and clamps a stale
// `current` first.
[[nodiscard]] std::size_t move_row_cursor(NavKey key, std::size_t current, std::size_t count,
                                          std::size_t page_rows) noexcept;

} // namespace tessera::ui::data_grid
