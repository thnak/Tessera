// SPDX-License-Identifier: MIT

//
// Data grid column visibility: hide and show by id, the last visible column stays, and the visible
// order and aria-colindex follow the layout (order and pins) without losing hidden columns' places.

#include "tessera/ui/data_grid/column_visibility.hpp"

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
using V = std::vector<std::uint32_t>;

void run() {
    ColumnVisibility cols(4);
    ColumnLayout layout(4);
    V out;
    expect(cols.count() == 4 && cols.visible_count() == 4, "all columns start visible");
    cols.visible_order(layout, out);
    expect(out == V{0, 1, 2, 3}, "visible order is the layout order");

    expect(cols.set_visible(1, false) && !cols.visible(1) && cols.visible_count() == 3, "hide one");
    expect(!cols.set_visible(1, false), "hiding a hidden column changes nothing");
    cols.visible_order(layout, out);
    expect(out == V{0, 2, 3}, "the hidden column is skipped");
    expect(cols.aria_col_index(layout, 0) == 1 && cols.aria_col_index(layout, 2) == 2 &&
               cols.aria_col_index(layout, 3) == 3,
           "aria-colindex counts visible columns only");
    expect(cols.aria_col_index(layout, 1) == 0 && cols.aria_col_index(layout, 99) == 0,
           "a hidden or unknown column has no index");

    // A reorder or pin moves visible columns; the hidden one keeps its place for when it returns.
    expect(layout.move_to(3, 0), "move column 3 to the front");
    cols.visible_order(layout, out);
    expect(out == V{3, 0, 2}, "visible order follows the layout");
    expect(cols.aria_col_index(layout, 0) == 2, "aria-colindex follows the layout");
    expect(cols.set_visible(1, true) && cols.visible_count() == 4, "show it again");
    cols.visible_order(layout, out);
    expect(out == V{3, 0, 1, 2}, "it returns to its position in the layout");

    // The last visible column cannot be hidden.
    expect(cols.set_visible(0, false) && cols.set_visible(1, false) && cols.set_visible(2, false),
           "hide down to one column");
    expect(!cols.set_visible(3, false) && cols.visible(3) && cols.visible_count() == 1,
           "the last visible column stays");
    expect(!cols.toggle(3) && cols.toggle(2) && cols.visible(2), "toggle shows, never empties");
    cols.show_all();
    expect(cols.visible_count() == 4 && cols.visible(0) && cols.visible(1), "show_all");

    expect(!cols.set_visible(9, true) && !cols.set_visible(9, false) && !cols.toggle(9),
           "an unknown id does nothing");
    ColumnVisibility none(0);
    ColumnLayout empty(0);
    none.visible_order(empty, out);
    expect(none.visible_count() == 0 && out.empty() && !none.toggle(0), "an empty grid");
    ColumnVisibility one(1);
    expect(!one.set_visible(0, false) && one.visible(0), "a one-column grid keeps its column");
}

} // namespace

int main() {
    run();
    return g_failures == 0 ? 0 : 1;
}
