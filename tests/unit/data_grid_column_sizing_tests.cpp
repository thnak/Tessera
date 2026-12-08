// SPDX-License-Identifier: MIT
//
// Data grid column sizing: clamped widths, key steps and drag deltas.

#include "tessera/ui/data_grid/column_sizing.hpp"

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
    ColumnSizing sizing(3, 120, 48, 400);
    expect(sizing.size() == 3 && sizing.width(0) == 120 && sizing.total_width() == 360,
           "initial widths");
    expect(sizing.set_width(1, 200) && sizing.width(1) == 200, "set a width");
    expect(!sizing.set_width(1, 200), "the same width is no change");
    expect(sizing.set_width(1, 10) && sizing.width(1) == 48, "clamps to the minimum");
    expect(sizing.set_width(1, 9000) && sizing.width(1) == 400, "clamps to the maximum");
    expect(sizing.resize_by(0, 16) && sizing.width(0) == 136, "a key step adds");
    expect(sizing.resize_by(0, -1000) && sizing.width(0) == 48,
           "a big negative step stops at the minimum");
    expect(sizing.drag_width(2, 120, 30) && sizing.width(2) == 150,
           "a drag adds to the start width");
    expect(sizing.drag_width(2, 120, 31) && sizing.width(2) == 151,
           "the next move is relative to the start, not 150");
    expect(!sizing.set_width(7, 100) && sizing.width(7) == 0, "a column out of range is ignored");
    sizing.reset(100);
    expect(sizing.width(0) == 100 && sizing.width(2) == 100, "reset");
    ColumnSizing swapped(1, 500, 300, 100);
    expect(swapped.min_width() == 100 && swapped.max_width() == 300 && swapped.width(0) == 300,
           "a swapped range is normalized and the initial width clamped");
}

} // namespace

int main() {
    run();
    if (g_failures != 0) {
        std::fprintf(stderr, "data_grid_column_sizing: %d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("data_grid_column_sizing: ok");
    return 0;
}
