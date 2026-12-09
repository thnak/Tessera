// SPDX-License-Identifier: MIT

//
// Data grid two-dimensional cell movement over the whole result: arrows, Home, End, Ctrl, pages, no
// wrap.

#include "tessera/ui/data_grid/cell_cursor.hpp"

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

void run() {
    const CellPos mid{5, 3};
    expect(move_cell_cursor(CellKey::Right, mid, 100, 6, 10) == CellPos{5, 4}, "right");
    expect(move_cell_cursor(CellKey::Right, {5, 5}, 100, 6, 10) == CellPos{5, 5},
           "right stops at the row end (no wrap to the next row)");
    expect(move_cell_cursor(CellKey::Left, {5, 0}, 100, 6, 10) == CellPos{5, 0},
           "left stops at the first column (no wrap)");
    expect(move_cell_cursor(CellKey::Left, mid, 100, 6, 10) == CellPos{5, 2}, "left");
    expect(move_cell_cursor(CellKey::Down, mid, 100, 6, 10) == CellPos{6, 3},
           "down keeps the column");
    expect(move_cell_cursor(CellKey::Up, mid, 100, 6, 10) == CellPos{4, 3}, "up keeps the column");
    expect(move_cell_cursor(CellKey::Up, {0, 2}, 100, 6, 10) == CellPos{0, 2}, "up stops at row 0");
    expect(move_cell_cursor(CellKey::Down, {99, 2}, 100, 6, 10) == CellPos{99, 2},
           "down stops at the last row");
    expect(move_cell_cursor(CellKey::Home, mid, 100, 6, 10) == CellPos{5, 0},
           "home is the row start");
    expect(move_cell_cursor(CellKey::End, mid, 100, 6, 10) == CellPos{5, 5}, "end is the row end");
    expect(move_cell_cursor(CellKey::CtrlHome, mid, 100, 6, 10) == CellPos{0, 0}, "ctrl+home");
    expect(move_cell_cursor(CellKey::CtrlEnd, mid, 100, 6, 10) == CellPos{99, 5}, "ctrl+end");
    expect(move_cell_cursor(CellKey::PageDown, {50, 1}, 100, 6, 10) == CellPos{60, 1}, "page down");
    expect(move_cell_cursor(CellKey::PageDown, {95, 1}, 100, 6, 10) == CellPos{99, 1},
           "page down clamps");
    expect(move_cell_cursor(CellKey::PageUp, {5, 1}, 100, 6, 10) == CellPos{0, 1},
           "page up clamps");
    expect(move_cell_cursor(CellKey::PageUp, {50, 1}, 100, 6, 0) == CellPos{49, 1},
           "page size 0 counts as 1");
    expect(move_cell_cursor(CellKey::Down, {3, 3}, 0, 6, 10) == CellPos{0, 0}, "no rows");
    expect(move_cell_cursor(CellKey::Down, {3, 3}, 10, 0, 10) == CellPos{0, 0}, "no columns");
    expect(move_cell_cursor(CellKey::Up, {500, 90}, 10, 4, 10) == CellPos{8, 3},
           "a stale cursor clamps first");
}

} // namespace

int main() {
    run();
    return g_failures == 0 ? 0 : 1;
}
