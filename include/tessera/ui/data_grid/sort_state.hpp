// SPDX-License-Identifier: MIT

// Sort state of a data grid column and a stable row order (docs/specs/components/DataGrid.md
// section 4, ADR-109). One sorted column at a time. A header click cycles ascending, descending,
// none on the same column and starts ascending on another. Sorting a client list is
// `stable_sort_rows` over an index permutation, so ties keep their input order and the data itself
// is never moved; a server-sorted grid sends the state with its request instead.

#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>

namespace tessera::ui::data_grid {

enum class SortDirection : std::uint8_t {
    None,
    Ascending,
    Descending,
};

struct SortState {
    int column = -1; // -1 = unsorted
    SortDirection direction = SortDirection::None;
    [[nodiscard]] friend bool operator==(const SortState&, const SortState&) = default;
};

// The state after a click on `column`: another column starts ascending; the same column goes
// ascending, descending, then back to unsorted.
[[nodiscard]] SortState next_sort(SortState current, int column) noexcept;

// The direction `state` gives `column` (None for any other column).
[[nodiscard]] SortDirection direction_of(SortState state, int column) noexcept;

// The `aria-sort` token (`"ascending"`, `"descending"`, `"none"`).
[[nodiscard]] std::string_view aria_sort(SortDirection direction) noexcept;

// Orders `order` (row indices) by `less(a, b)` on two row indices: ascending, descending (the
// comparison swapped, so ties keep input order either way), or untouched for None. Allocates a
// temporary buffer: call it on a sort change, never per frame.
template<typename Less>
void stable_sort_rows(std::span<std::uint32_t> order, SortDirection direction, Less&& less) {
    if (direction == SortDirection::Ascending) {
        std::stable_sort(order.begin(), order.end(),
                         [&](std::uint32_t a, std::uint32_t b) { return less(a, b); });
    } else if (direction == SortDirection::Descending) {
        std::stable_sort(order.begin(), order.end(),
                         [&](std::uint32_t a, std::uint32_t b) { return less(b, a); });
    }
}

} // namespace tessera::ui::data_grid
