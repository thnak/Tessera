// SPDX-License-Identifier: MIT
//
// Data grid page arithmetic: counts, clamping, windows for client and server paging.

#include "tessera/ui/data_grid/page_model.hpp"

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
    expect(page_count(0, 10) == 1, "an empty result is one page");
    expect(page_count(10, 10) == 1 && page_count(11, 10) == 2, "exact and partial last page");
    expect(page_count(95, 0) == 1, "page size 0 means no paging");
    expect(clamp_page(0, 95, 10) == 1, "page 0 becomes 1");
    expect(clamp_page(99, 95, 10) == 10, "a page past the end clamps to the last");
    expect(page_window(1, 95, 10) == PageWindow{0, 10}, "first page window");
    expect(page_window(10, 95, 10) == PageWindow{90, 95}, "short last page window");
    expect(page_window(50, 95, 10) == PageWindow{90, 95}, "a stale page reads the last window");
    expect(page_window(3, 0, 10) == PageWindow{0, 0}, "an empty result has an empty window");
    expect(page_window(2, 7, 0) == PageWindow{0, 7}, "no paging shows every row");
    expect(page_of_row(23, 95, 10) == 3, "row 23 is on page 3 of 10");
    expect(page_of_row(23, 95, 25) == 1, "a larger page keeps the row in view");
    expect(page_of_row(500, 95, 10) == 10, "a row past the end clamps");
    expect(page_of_row(5, 95, 0) == 1, "no paging is page 1");
}

} // namespace

int main() {
    run();
    if (g_failures != 0) {
        std::fprintf(stderr, "data_grid_page_model: %d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("data_grid_page_model: ok");
    return 0;
}
