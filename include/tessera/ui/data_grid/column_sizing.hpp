// SPDX-License-Identifier: MIT

// Column widths of a data grid with resize (docs/specs/components/DataGrid.md section 4, ADR-109).
// The widths are whole logical pixels, clamped to one [min, max] range for every column. The
// header and the cells of a column read the same width, so a resize is one write here and one
// re-render of the grid. A pointer drag adds the pointer delta to the width the drag started at
// (`drag_width`), so a drag never accumulates rounding; a key press adds a fixed step.

#pragma once

#include <cstddef>
#include <vector>

namespace tessera::ui::data_grid {

class ColumnSizing {
public:
    // `count` columns of `initial` px each. `min_width` <= `max_width`; both are normalized so a
    // swapped pair still works.
    ColumnSizing(std::size_t count, int initial, int min_width, int max_width);

    [[nodiscard]] std::size_t size() const noexcept {
        return widths_.size();
    }
    [[nodiscard]] int width(std::size_t column) const noexcept;
    [[nodiscard]] int min_width() const noexcept {
        return min_;
    }
    [[nodiscard]] int max_width() const noexcept {
        return max_;
    }
    // Sum of all widths (the grid's content width, for horizontal scrolling).
    [[nodiscard]] long long total_width() const noexcept;

    // Sets a width clamped to the range; returns whether it changed. A column out of range is
    // ignored.
    bool set_width(std::size_t column, int width) noexcept;
    // Adds a signed delta (a key step or a drag step); returns whether it changed.
    bool resize_by(std::size_t column, int delta) noexcept;
    // The width a drag that started at `start_width` and moved `delta` px asks for, applied.
    bool drag_width(std::size_t column, int start_width, int delta) noexcept;
    // Back to `initial` for every column.
    void reset(int initial) noexcept;

private:
    [[nodiscard]] int clamp(int width) const noexcept;

    std::vector<int> widths_;
    int min_ = 0;
    int max_ = 0;
};

} // namespace tessera::ui::data_grid
