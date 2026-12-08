// SPDX-License-Identifier: MIT
//
// Data grid keyboard row movement over the whole result: arrows, Home, End, pages, no wrap.

#include "tessera/ui/data_grid/row_cursor.hpp"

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
    expect(move_row_cursor(NavKey::Down, 0, 100, 10) == 1, "down");
    expect(move_row_cursor(NavKey::Down, 99, 100, 10) == 99,
           "down stops at the last row (no wrap)");
    expect(move_row_cursor(NavKey::Up, 0, 100, 10) == 0, "up stops at the first row (no wrap)");
    expect(move_row_cursor(NavKey::Up, 5, 100, 10) == 4, "up");
    expect(move_row_cursor(NavKey::Home, 50, 100, 10) == 0, "home");
    expect(move_row_cursor(NavKey::End, 50, 100, 10) == 99, "end");
    expect(move_row_cursor(NavKey::PageDown, 50, 100, 10) == 60, "page down moves a page");
    expect(move_row_cursor(NavKey::PageDown, 95, 100, 10) == 99, "page down clamps");
    expect(move_row_cursor(NavKey::PageUp, 5, 100, 10) == 0, "page up clamps");
    expect(move_row_cursor(NavKey::PageUp, 50, 100, 0) == 49, "page size 0 counts as 1");
    expect(move_row_cursor(NavKey::Down, 3, 0, 10) == 0, "an empty grid has no row");
    expect(move_row_cursor(NavKey::Up, 500, 10, 10) == 8, "a stale cursor clamps first");
}

} // namespace

int main() {
    run();
    if (g_failures != 0) {
        std::fprintf(stderr, "data_grid_row_cursor: %d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("data_grid_row_cursor: ok");
    return 0;
}
