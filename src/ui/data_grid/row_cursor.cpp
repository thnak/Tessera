// SPDX-License-Identifier: MIT

#include "tessera/ui/data_grid/row_cursor.hpp"

#include <algorithm>

namespace tessera::ui::data_grid {

std::size_t move_row_cursor(NavKey key, std::size_t current, std::size_t count,
                            std::size_t page_rows) noexcept {
    if (count == 0) {
        return 0;
    }
    const std::size_t last = count - 1;
    const std::size_t at = std::min(current, last);
    const std::size_t page = std::max<std::size_t>(page_rows, 1);
    switch (key) {
    case NavKey::Up:
        return at == 0 ? 0 : at - 1;
    case NavKey::Down:
        return std::min(at + 1, last);
    case NavKey::Home:
        return 0;
    case NavKey::End:
        return last;
    case NavKey::PageUp:
        return at < page ? 0 : at - page;
    case NavKey::PageDown:
        return std::min(at + page, last);
    }
    return at;
}

} // namespace tessera::ui::data_grid
