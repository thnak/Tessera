// SPDX-License-Identifier: MIT

#include "tessera/ui/data_grid/column_visibility.hpp"

namespace tessera::ui::data_grid {

ColumnVisibility::ColumnVisibility(std::size_t count)
    : shown_(count, true),
      visible_count_(count) {}

bool ColumnVisibility::visible(std::uint32_t id) const noexcept {
    return id < shown_.size() && shown_[id];
}

bool ColumnVisibility::set_visible(std::uint32_t id, bool shown) {
    if (id >= shown_.size() || shown_[id] == shown) {
        return false;
    }
    if (!shown && visible_count_ == 1) {
        return false;
    }
    shown_[id] = shown;
    if (shown) {
        ++visible_count_;
    } else {
        --visible_count_;
    }
    return true;
}

bool ColumnVisibility::toggle(std::uint32_t id) {
    return set_visible(id, !visible(id));
}

void ColumnVisibility::show_all() noexcept {
    shown_.assign(shown_.size(), true);
    visible_count_ = shown_.size();
}

void ColumnVisibility::visible_order(const ColumnLayout& layout,
                                     std::vector<std::uint32_t>& out) const {
    out.clear();
    for (std::uint32_t id : layout.order()) {
        if (visible(id)) {
            out.push_back(id);
        }
    }
}

std::size_t ColumnVisibility::aria_col_index(const ColumnLayout& layout,
                                             std::uint32_t id) const noexcept {
    if (!visible(id)) {
        return 0;
    }
    std::size_t index = 0;
    for (std::uint32_t candidate : layout.order()) {
        if (visible(candidate)) {
            ++index;
        }
        if (candidate == id) {
            return index;
        }
    }
    return 0;
}

} // namespace tessera::ui::data_grid
