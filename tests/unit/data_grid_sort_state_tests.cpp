// SPDX-License-Identifier: MIT
//
// Data grid sort state: the click cycle, aria-sort tokens and a stable index order.

#include "tessera/ui/data_grid/sort_state.hpp"

#include <cstdint>
#include <cstdio>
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

void run() {
    SortState s;
    s = next_sort(s, 2);
    expect(s == SortState{2, SortDirection::Ascending}, "first click is ascending");
    s = next_sort(s, 2);
    expect(s == SortState{2, SortDirection::Descending}, "second click is descending");
    s = next_sort(s, 2);
    expect(s == SortState{}, "third click clears the sort");
    s = next_sort(SortState{2, SortDirection::Descending}, 5);
    expect(s == SortState{5, SortDirection::Ascending}, "another column starts ascending");
    expect(next_sort(s, -1) == SortState{}, "a negative column clears");
    expect(direction_of(s, 5) == SortDirection::Ascending,
           "the sorted column reports its direction");
    expect(direction_of(s, 4) == SortDirection::None, "other columns report none");
    expect(aria_sort(SortDirection::Ascending) == "ascending", "aria-sort ascending");
    expect(aria_sort(SortDirection::Descending) == "descending", "aria-sort descending");
    expect(aria_sort(SortDirection::None) == "none", "aria-sort none");

    // Keys with ties: rows 0..5 have keys 2 1 2 1 3 2.
    const std::vector<int> key{2, 1, 2, 1, 3, 2};
    const auto less = [&](std::uint32_t a, std::uint32_t b) { return key[a] < key[b]; };
    std::vector<std::uint32_t> order{0, 1, 2, 3, 4, 5};
    stable_sort_rows(order, SortDirection::Ascending, less);
    expect((order == std::vector<std::uint32_t>{1, 3, 0, 2, 5, 4}),
           "ascending keeps ties in input order");
    order = {0, 1, 2, 3, 4, 5};
    stable_sort_rows(order, SortDirection::Descending, less);
    expect((order == std::vector<std::uint32_t>{4, 0, 2, 5, 1, 3}),
           "descending keeps ties in input order");
    order = {5, 4, 3, 2, 1, 0};
    stable_sort_rows(order, SortDirection::None, less);
    expect((order == std::vector<std::uint32_t>{5, 4, 3, 2, 1, 0}), "none leaves the order alone");
}

} // namespace

int main() {
    run();
    if (g_failures != 0) {
        std::fprintf(stderr, "data_grid_sort_state: %d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("data_grid_sort_state: ok");
    return 0;
}
