// SPDX-License-Identifier: MIT

#include "tessera/ui/data_grid/sort_state.hpp"

namespace tessera::ui::data_grid {

SortState next_sort(SortState current, int column) noexcept {
    if (column < 0) {
        return {};
    }
    if (current.column != column || current.direction == SortDirection::None) {
        return {column, SortDirection::Ascending};
    }
    if (current.direction == SortDirection::Ascending) {
        return {column, SortDirection::Descending};
    }
    return {};
}

SortDirection direction_of(SortState state, int column) noexcept {
    return state.column == column ? state.direction : SortDirection::None;
}

std::string_view aria_sort(SortDirection direction) noexcept {
    switch (direction) {
    case SortDirection::Ascending:
        return "ascending";
    case SortDirection::Descending:
        return "descending";
    case SortDirection::None:
        break;
    }
    return "none";
}

} // namespace tessera::ui::data_grid
