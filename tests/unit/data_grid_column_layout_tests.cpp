// SPDX-License-Identifier: MIT

//
// Data grid column order and pinning: moves stay inside their zone, pinning joins the inner edge.

#include "tessera/ui/data_grid/column_layout.hpp"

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

std::vector<std::uint32_t> order_of(const ColumnLayout& layout) {
    const auto span = layout.order();
    return {span.begin(), span.end()};
}

using V = std::vector<std::uint32_t>;

void run() {
    ColumnLayout layout(5);
    expect(order_of(layout) == V{0, 1, 2, 3, 4}, "the declared order to start");
    expect(layout.move_by(1, 2) && order_of(layout) == V{0, 2, 3, 1, 4}, "move right by two");
    expect(layout.move_by(1, -9) && order_of(layout) == V{1, 0, 2, 3, 4}, "move left clamps at 0");
    expect(!layout.move_by(1, -1), "already first: no change");
    expect(layout.move_to(4, 0) && order_of(layout) == V{4, 1, 0, 2, 3}, "move to a position");
    expect(!layout.move_to(99, 0) && !layout.move_by(99, 1), "an unknown id does nothing");
    expect(layout.position_of(0) == 2 && layout.position_of(99) == 5, "position_of");

    ColumnLayout pinned(6);
    expect(pinned.set_pin(3, Pin::Start) && order_of(pinned) == V{3, 0, 1, 2, 4, 5},
           "pin to start moves the column to the front");
    expect(pinned.set_pin(5, Pin::Start) && order_of(pinned) == V{3, 5, 0, 1, 2, 4},
           "a second start pin joins the inner edge of the start zone");
    expect(pinned.set_pin(0, Pin::End) && order_of(pinned) == V{3, 5, 1, 2, 4, 0},
           "pin to end moves the column to the back");
    expect(pinned.set_pin(1, Pin::End) && order_of(pinned) == V{3, 5, 2, 4, 1, 0},
           "a second end pin joins the inner edge of the end zone");
    expect(pinned.pinned_start_count() == 2 && pinned.pinned_end_count() == 2, "zone sizes");
    expect(!pinned.set_pin(3, Pin::Start), "pinning to the same zone changes nothing");

    // A move never crosses a pin edge.
    expect(pinned.move_by(2, 9) && order_of(pinned) == V{3, 5, 4, 2, 1, 0},
           "a middle column stops at the end zone");
    expect(pinned.move_by(2, -9) && order_of(pinned) == V{3, 5, 2, 4, 1, 0},
           "and at the start zone");
    expect(pinned.move_by(3, 1) && order_of(pinned) == V{5, 3, 2, 4, 1, 0},
           "a start-pinned column moves inside the start zone");
    expect(!pinned.move_by(3, 1), "and stops at its zone edge");
    expect(pinned.move_by(0, -1) && order_of(pinned) == V{5, 3, 2, 4, 0, 1},
           "an end-pinned column moves inside the end zone");

    // Unpinning returns a column to the middle edge next to the zone it left.
    expect(pinned.set_pin(5, Pin::None) && order_of(pinned) == V{3, 5, 2, 4, 0, 1},
           "unpin from start joins the start of the middle");
    expect(pinned.set_pin(1, Pin::None) && order_of(pinned) == V{3, 5, 2, 4, 1, 0},
           "unpin from end joins the end of the middle");
    expect(pinned.set_pin(0, Pin::None) && order_of(pinned) == V{3, 5, 2, 4, 1, 0} &&
               pinned.pinned_end_count() == 0,
           "unpinning the last end column leaves it at the end of the middle");
    expect(pinned.set_pin(3, Pin::End) && order_of(pinned) == V{5, 2, 4, 1, 0, 3} &&
               pinned.pinned_start_count() == 0 && pinned.pinned_end_count() == 1,
           "start to end moves across the whole row");
    expect(pinned.pin_of(3) == Pin::End && pinned.pin_of(0) == Pin::None, "pin_of");

    ColumnLayout zones(5);
    (void)zones.set_pin(0, Pin::Start);
    (void)zones.set_pin(1, Pin::Start);
    (void)zones.set_pin(3, Pin::End);
    (void)zones.set_pin(4, Pin::End);
    tessera::ui::data_grid::ColumnSizing widths(5, 100, 10, 900);
    (void)widths.set_width(0, 120);
    (void)widths.set_width(3, 60);
    using tessera::ui::data_grid::pin_offset;
    expect(pin_offset(zones, widths, zones.order(), 0, 36) == 36 &&
               pin_offset(zones, widths, zones.order(), 1, 36) == 156,
           "a start column is held after the lead and the pinned columns before it");
    // The end zone reads 4 then 3: a newly pinned column joins the zone's inner edge.
    expect(pin_offset(zones, widths, zones.order(), 3, 36) == 0 &&
               pin_offset(zones, widths, zones.order(), 4, 36) == 60,
           "an end column is held before the pinned columns after it");
    expect(pin_offset(zones, widths, zones.order(), 2, 36) == 0, "an unpinned column has none");

    ColumnLayout empty(0);
    expect(empty.order().empty() && !empty.move_by(0, 1), "an empty layout");
    ColumnLayout one(1);
    expect(!one.move_by(0, 1) && one.set_pin(0, Pin::End) && order_of(one) == V{0}, "one column");
}

} // namespace

int main() {
    run();
    return g_failures == 0 ? 0 : 1;
}
