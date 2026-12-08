// SPDX-License-Identifier: MIT

#include "tessera/ui/data_grid/page_model.hpp"

#include <algorithm>

namespace tessera::ui::data_grid {

std::size_t page_count(std::size_t total, std::size_t page_size) noexcept {
    if (page_size == 0 || total == 0) {
        return 1;
    }
    return total / page_size + (total % page_size != 0 ? 1 : 0);
}

std::size_t clamp_page(std::size_t page, std::size_t total, std::size_t page_size) noexcept {
    return std::clamp<std::size_t>(page, 1, page_count(total, page_size));
}

PageWindow page_window(std::size_t page, std::size_t total, std::size_t page_size) noexcept {
    if (page_size == 0) {
        return {0, total};
    }
    const std::size_t clamped = clamp_page(page, total, page_size);
    const std::size_t first = std::min(total, (clamped - 1) * page_size);
    return {first, std::min(total, first + page_size)};
}

std::size_t page_of_row(std::size_t first_row, std::size_t total, std::size_t page_size) noexcept {
    if (page_size == 0) {
        return 1;
    }
    return clamp_page(first_row / page_size + 1, total, page_size);
}

} // namespace tessera::ui::data_grid
