// SPDX-License-Identifier: MIT

// Page arithmetic of a data grid (docs/specs/components/DataGrid.md section 4, ADR-109). Pure,
// allocation-free and 1-based for pages, 0-based half-open for rows. A client-paged grid slices its
// own list with `page_window`; a server-paged one sends `page_window(...).first` and the page size
// as the offset and limit of its request and takes `total` from the response.

#pragma once

#include <cstddef>

namespace tessera::ui::data_grid {

// Rows [first, last) of one page.
struct PageWindow {
    std::size_t first = 0;
    std::size_t last = 0;
    [[nodiscard]] friend bool operator==(const PageWindow&, const PageWindow&) = default;
};

// Number of pages for `total` rows; at least 1 (an empty result is one empty page). A page size of
// 0 means "no paging": one page.
[[nodiscard]] std::size_t page_count(std::size_t total, std::size_t page_size) noexcept;

// Clamps `page` into [1, page_count]; page 0 becomes 1. Use it when the total shrinks (a filter, a
// delete) so the grid never shows a page past the end.
[[nodiscard]] std::size_t clamp_page(std::size_t page, std::size_t total,
                                     std::size_t page_size) noexcept;

// The rows of `page` (clamped first); an empty window at `total` for an empty result. A page size
// of 0 returns all rows.
[[nodiscard]] PageWindow page_window(std::size_t page, std::size_t total,
                                     std::size_t page_size) noexcept;

// The page that still shows `first_row` after the page size changes, so a resize keeps the reader's
// place.
[[nodiscard]] std::size_t page_of_row(std::size_t first_row, std::size_t total,
                                      std::size_t page_size) noexcept;

} // namespace tessera::ui::data_grid
