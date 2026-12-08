// SPDX-License-Identifier: MIT

#include "tessera/ui/data_grid/column_sizing.hpp"

#include <algorithm>
#include <numeric>

namespace tessera::ui::data_grid {

ColumnSizing::ColumnSizing(std::size_t count, int initial, int min_width, int max_width)
    : min_(std::min(min_width, max_width)),
      max_(std::max(min_width, max_width)) {
    widths_.assign(count, std::clamp(initial, min_, max_));
}

int ColumnSizing::clamp(int width) const noexcept {
    return std::clamp(width, min_, max_);
}

int ColumnSizing::width(std::size_t column) const noexcept {
    return column < widths_.size() ? widths_[column] : 0;
}

long long ColumnSizing::total_width() const noexcept {
    return std::accumulate(widths_.begin(), widths_.end(), 0LL);
}

bool ColumnSizing::set_width(std::size_t column, int width) noexcept {
    if (column >= widths_.size()) {
        return false;
    }
    const int next = clamp(width);
    const bool changed = next != widths_[column];
    widths_[column] = next;
    return changed;
}

bool ColumnSizing::resize_by(std::size_t column, int delta) noexcept {
    if (column >= widths_.size()) {
        return false;
    }
    return set_width(column, widths_[column] + delta);
}

bool ColumnSizing::drag_width(std::size_t column, int start_width, int delta) noexcept {
    return set_width(column, start_width + delta);
}

void ColumnSizing::reset(int initial) noexcept {
    std::fill(widths_.begin(), widths_.end(), clamp(initial));
}

} // namespace tessera::ui::data_grid
