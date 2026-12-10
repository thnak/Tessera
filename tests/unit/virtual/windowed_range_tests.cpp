// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/virtual/windowed_range.hpp"

#include <cmath>

namespace {

using tessera::ui::virtualization::ItemGeometry;
using tessera::ui::virtualization::windowed_range;
using tessera::ui::virtualization::WindowedRange;
using tessera::ui::virtualization::WindowedViewport;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "windowed_range: " << message << "\n";
    }
    return condition;
}

bool near(float a, float b) {
    return std::fabs(a - b) <= 1.0e-3f;
}

// 100 rows of 30 px with a 6 px gap: stride 36, total 3594.
ItemGeometry make(std::size_t count = 100) {
    ItemGeometry geometry(ItemGeometry::Config{1000, 30.0f, 6.0f});
    if (!geometry.set_count(count)) {
        tessera::testing::err() << "windowed_range: setup failed\n";
    }
    return geometry;
}

bool middle_window() {
    const ItemGeometry g = make();
    // Window [700 - 100, 700 + 360 + 100] - 20 origin = [580, 1140].
    const WindowedRange r = windowed_range(g, WindowedViewport{700.0f, 360.0f, 20.0f, 100.0f});
    // Row 16 spans 576..606 and is the first overlapping 580; 1140 falls in row 31's slot.
    return expect(r.valid, "valid") && expect(r.range.first == 16, "first") &&
           expect(r.range.last == 32, "last") &&
           expect(near(r.before, 16 * 36.0f - 6.0f), "spacer before") &&
           expect(near(r.after, g.total_extent() - g.item_offset(32)), "spacer after");
}

bool spacers_keep_the_extent() {
    const ItemGeometry g = make();
    const WindowedRange r = windowed_range(g, WindowedViewport{900.0f, 400.0f, 0.0f, 50.0f});
    const std::size_t rows = r.range.count();
    // spacer + gap + rows (with their gaps) + gap + spacer == the whole list.
    const float rows_extent = g.item_offset(r.range.last) - g.item_offset(r.range.first) - 6.0f;
    // (the item before the range end has no trailing gap in offset(), hence the single - 6.)
    const float whole = r.before + 6.0f + rows_extent + 6.0f + r.after;
    return expect(rows > 0, "rows realized") &&
           expect(std::fabs(whole - g.total_extent()) <= 0.05f, "extent");
}

bool list_ends() {
    const ItemGeometry g = make();
    const WindowedRange top = windowed_range(g, WindowedViewport{0.0f, 300.0f, 0.0f, 0.0f});
    const WindowedRange bottom =
        windowed_range(g, WindowedViewport{g.total_extent() - 300.0f, 300.0f, 0.0f, 0.0f});
    return expect(top.range.first == 0 && near(top.before, 0.0f), "no spacer before at the top") &&
           expect(top.after > 0.0f, "spacer after at the top") &&
           expect(bottom.range.last == 100 && near(bottom.after, 0.0f),
                  "no spacer after at the bottom") &&
           expect(bottom.before > 0.0f, "spacer before at the bottom");
}

bool list_off_screen() {
    const ItemGeometry g = make();
    // The list starts 5000 px down; the viewport is at the top: nothing realized, one spacer.
    const WindowedRange below = windowed_range(g, WindowedViewport{0.0f, 600.0f, 5000.0f, 100.0f});
    // The viewport is far past the end of the list.
    const WindowedRange above = windowed_range(g, WindowedViewport{9000.0f, 600.0f, 0.0f, 100.0f});
    return expect(below.valid && below.range.empty() && below.range.first == 0,
                  "before the list") &&
           expect(near(below.after, g.total_extent()), "after spacer is the list") &&
           expect(above.valid && above.range.empty() && above.range.first == 100,
                  "past the list") &&
           expect(near(above.before, g.total_extent()), "before spacer is the list");
}

bool partial_overlap_at_top() {
    const ItemGeometry g = make();
    // The list starts 200 px below the scroll offset; the window reaches 150 px into it.
    const WindowedRange r = windowed_range(g, WindowedViewport{0.0f, 350.0f, 200.0f, 0.0f});
    return expect(r.range.first == 0, "starts at the first row") &&
           expect(r.range.last == 5, "rows within the viewport") &&
           expect(near(r.before, 0.0f), "no spacer before");
}

bool degenerate() {
    const ItemGeometry empty = make(0);
    const ItemGeometry g = make();
    return expect(!windowed_range(empty, WindowedViewport{0.0f, 600.0f, 0.0f, 0.0f}).valid,
                  "empty list is not windowed") &&
           expect(!windowed_range(g, WindowedViewport{0.0f, 0.0f, 0.0f, 0.0f}).valid,
                  "no viewport extent is not windowed") &&
           expect(windowed_range(g, WindowedViewport{0.0f, 300.0f, 0.0f, -50.0f}) ==
                      windowed_range(g, WindowedViewport{0.0f, 300.0f, 0.0f, 0.0f}),
                  "a negative overscan counts as none");
}

bool measured_rows_move_the_range() {
    ItemGeometry g = make();
    const WindowedViewport view{720.0f, 300.0f, 0.0f, 0.0f};
    const WindowedRange before = windowed_range(g, view);
    // Rows above the window turn out taller than estimated: the same scroll shows earlier rows.
    for (std::size_t i = 0; i < 10; ++i) {
        (void)g.refine_measure(i, 90.0f);
    }
    const WindowedRange after = windowed_range(g, view);
    return expect(after.range.first < before.range.first, "range follows the measured offsets") &&
           expect(windowed_range(g, view) == after, "deterministic");
}

bool pinning_a_row() {
    using tessera::ui::virtualization::pin_row;
    const auto inside = pin_row({10, 30}, 20, 100);
    const auto above = pin_row({10, 30}, 4, 100);
    const auto below = pin_row({10, 30}, 40, 100);
    const auto far_row = pin_row({10, 30}, 290, 300);
    const auto empty = pin_row({0, 0}, 7, 100);
    const auto past_end = pin_row({10, 30}, 100, 100);
    return expect(!inside.pinned && inside.range.first == 10 && inside.range.last == 30,
                  "a row inside is left alone") &&
           expect(above.pinned && above.range.first == 4 && above.range.last == 30,
                  "a row above stretches the front") &&
           expect(below.pinned && below.range.first == 10 && below.range.last == 41,
                  "a row below stretches the back") &&
           expect(!far_row.pinned && far_row.range.first == 10 && far_row.range.last == 30,
                  "a row too far away is not pinned") &&
           expect(empty.pinned && empty.range.first == 7 && empty.range.last == 8,
                  "an empty window becomes the one row") &&
           expect(!past_end.pinned, "an index past the list is ignored");
}

bool scroll_target() {
    using tessera::ui::virtualization::windowed_scroll_target;
    const ItemGeometry g = make();
    // Row 50 starts at 50 * 36 = 1800; the origin shifts it by 20.
    return expect(near(windowed_scroll_target(g, 50, 20.0f, 400.0f, 0.0f), 1820.0f),
                  "top alignment") &&
           expect(near(windowed_scroll_target(g, 50, 20.0f, 400.0f, 1.0f), 1820.0f - 370.0f),
                  "bottom alignment leaves the row at the bottom edge") &&
           expect(near(windowed_scroll_target(g, 0, 0.0f, 400.0f, 1.0f), 0.0f), "clamped at 0") &&
           expect(near(windowed_scroll_target(g, 500, 0.0f, 400.0f, 0.0f), 0.0f),
                  "past the list is 0");
}

} // namespace

int main() {
    const bool ok = middle_window() && spacers_keep_the_extent() && list_ends() &&
                    list_off_screen() && partial_overlap_at_top() && degenerate() &&
                    measured_rows_move_the_range() && pinning_a_row() && scroll_target();
    return ok ? 0 : 1;
}
