// SPDX-License-Identifier: MIT

// Which columns of a data grid are shown (docs/specs/components/DataGrid.md section 4.2, ADR-109,
// issue #1531). Columns are the stable ids `0..count-1` of `ColumnLayout`; hiding one keeps its id,
// order and pin, so showing it again puts it back where it was. At least one column always stays
// visible, because a grid with no column has no header to restore it from. The caller renders only
// the cells `visible_order` returns and states each cell's `aria-colindex` from `aria_col_index`.
// Plain C++ state that changes on a user action, never per frame.

#pragma once

#include "tessera/ui/data_grid/column_layout.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui::data_grid {

class ColumnVisibility {
public:
    explicit ColumnVisibility(std::size_t count);

    [[nodiscard]] std::size_t count() const noexcept {
        return shown_.size();
    }
    [[nodiscard]] std::size_t visible_count() const noexcept {
        return visible_count_;
    }
    // False for an unknown id.
    [[nodiscard]] bool visible(std::uint32_t id) const noexcept;

    // Shows or hides `id`. Hiding the last visible column, or an unknown id, changes nothing.
    // Returns whether anything changed.
    bool set_visible(std::uint32_t id, bool shown);
    // Flips `id` through `set_visible`.
    bool toggle(std::uint32_t id);
    void show_all() noexcept;

    // Replaces `out` with the visible ids in the layout's left-to-right order.
    void visible_order(const ColumnLayout& layout, std::vector<std::uint32_t>& out) const;
    // The 1-based position of `id` among the visible columns of `layout` (the `aria-colindex` of
    // its cells), or 0 when it is hidden or unknown.
    [[nodiscard]] std::size_t aria_col_index(const ColumnLayout& layout,
                                             std::uint32_t id) const noexcept;

private:
    std::vector<bool> shown_;
    std::size_t visible_count_ = 0;
};

} // namespace tessera::ui::data_grid
