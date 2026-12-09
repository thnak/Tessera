// SPDX-License-Identifier: MIT

//
// Data grid models over a very large result (virtualization checks): the arithmetic and the bounded
// containers stay correct at one million rows, with no per-row state for rows nobody touched.

#include "tessera/ui/data_grid/cell_cursor.hpp"
#include "tessera/ui/data_grid/column_sizing.hpp"
#include "tessera/ui/data_grid/page_model.hpp"
#include "tessera/ui/data_grid/row_cursor.hpp"
#include "tessera/ui/data_grid/selection_model.hpp"
#include "tessera/ui/data_grid/sort_state.hpp"

#include <cstdint>
#include <cstdio>
#include <numeric>
#include <string>
#include <vector>

namespace {
int g_failures = 0;
void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

using namespace tessera::ui::data_grid;

constexpr std::size_t kRows = 1'000'000;

void run() {
    // Paging: the last page of a million rows and a size change that keeps the reader's place.
    expect(page_count(kRows, 50) == 20000, "a million rows in pages of 50");
    const PageWindow last = page_window(20000, kRows, 50);
    expect(last.first == 999950 && last.last == kRows, "the last page window");
    expect(page_of_row(123456, kRows, 100) == 1235, "a page size change keeps the row in view");

    // Cursor movement is arithmetic over the count: no rows are realized to move to the end.
    expect(move_row_cursor(NavKey::End, 0, kRows, 30) == kRows - 1, "End reaches row 999999");
    expect(move_row_cursor(NavKey::PageDown, 500000, kRows, 30) == 500030,
           "page down in the middle");
    expect(move_cell_cursor(CellKey::CtrlEnd, {}, kRows, 8, 30) == CellPos{kRows - 1, 7},
           "Ctrl+End is the last cell of the last row");

    // Selection is by id and bounded: a range over 50k rows, the bound, and deselect by page.
    std::vector<std::int64_t> visible(50000);
    std::iota(visible.begin(), visible.end(), std::int64_t{900000});
    SelectionModel selection(SelectionMode::Multiple, 60000);
    expect(selection.click(900010, visible, {}), "a plain click");
    expect(selection.click(949999, visible, {.range = true}) && selection.count() == 49990,
           "a range over a large window selects each row once");
    expect(selection.state_of(visible) == SelectAllState::Some, "the header is mixed");
    expect(selection.select_all(visible) && selection.state_of(visible) == SelectAllState::All &&
               selection.count() == 50000,
           "select all of the rows in view");
    std::vector<std::int64_t> other(20000);
    std::iota(other.begin(), other.end(), std::int64_t{0});
    expect(selection.select_all(other) && selection.count() == 60000,
           "the capacity stops the selection (60000 of 70000)");
    expect(selection.deselect(visible) && selection.count() == 10000,
           "deselecting a page leaves the other pages selected");
    expect(selection.contains(5) && !selection.contains(900010), "membership by id");

    // Sorting 200k indices: stable on ties in both directions, and only an index buffer.
    std::vector<std::uint32_t> order(200000);
    std::iota(order.begin(), order.end(), std::uint32_t{0});
    const auto key = [](std::uint32_t row) { return row % 7; };
    stable_sort_rows(order, SortDirection::Ascending,
                     [&](std::uint32_t a, std::uint32_t b) { return key(a) < key(b); });
    bool sorted = true;
    for (std::size_t i = 1; i < order.size() && sorted; ++i) {
        const std::uint32_t k0 = key(order[i - 1]);
        const std::uint32_t k1 = key(order[i]);
        sorted = k0 < k1 || (k0 == k1 && order[i - 1] < order[i]);
    }
    expect(sorted, "ascending is ordered and ties keep input order");
    stable_sort_rows(order, SortDirection::Descending,
                     [&](std::uint32_t a, std::uint32_t b) { return key(a) < key(b); });
    sorted = true;
    for (std::size_t i = 1; i < order.size() && sorted; ++i) {
        const std::uint32_t k0 = key(order[i - 1]);
        const std::uint32_t k1 = key(order[i]);
        sorted = k0 > k1 || (k0 == k1 && order[i - 1] < order[i]);
    }
    expect(sorted, "descending is ordered and ties still keep input order");
}

} // namespace

int main() {
    run();
    return g_failures == 0 ? 0 : 1;
}
