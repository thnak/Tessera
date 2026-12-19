// SPDX-License-Identifier: MIT
//
// Hostile-CSS limits of the grid engine (issues #1479, #1480). Untrusted stylesheets reach layout
// on the UI thread, so an auto-placed item whose span exceeds the track count must terminate, and a
// span large enough to overflow the occupancy grid must be clamped, never allocated
// (docs/specs/grid-v1.md section 3.2). The cursor pass itself is exercised directly, because a
// clamped span never produces the unsatisfiable value a buggy clamp would loop on.

#include "grid_engine.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::layout::detail::GridContentBox;
using tessera::ui::layout::detail::GridEngine;
using tessera::ui::layout::detail::GridItemLayout;
using tessera::ui::layout::detail::GridItemLayouter;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "grid_limits: " << message << "\n";
    }
    return condition;
}

ComputedStyle style(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle result;
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    return result;
}

LayoutInput node(std::uint64_t id, ComputedStyle computed, std::vector<LayoutInput> children = {}) {
    LayoutInput result;
    result.id = id;
    result.style = std::move(computed);
    result.children = std::move(children);
    return result;
}

const LayoutBox* find(const LayoutResult& result, std::uint64_t id) {
    for (const LayoutBox& box : result.boxes) {
        if (box.id == id) {
            return &box;
        }
    }
    return nullptr;
}

bool box_is(const LayoutResult& result, std::uint64_t id, float x, float y, float width,
            float height) {
    const LayoutBox* box = find(result, id);
    const auto near = [](float lhs, float rhs) { return std::abs(lhs - rhs) <= 0.01f; };
    if (box == nullptr) {
        tessera::testing::err() << "  box " << id << " missing\n";
        return false;
    }
    const bool matched = near(box->bounds.x, x) && near(box->bounds.y, y) &&
                         near(box->bounds.width, width) && near(box->bounds.height, height);
    if (!matched) {
        tessera::testing::err() << "  box " << id << " expected " << x << "," << y << " " << width
                                << "x" << height << " got " << box->bounds.x << "," << box->bounds.y
                                << " " << box->bounds.width << "x" << box->bounds.height << "\n";
    }
    return matched;
}

// A zero-sized but non-empty grid-item layouter: the tests below only assert placement, and an
// empty box list would leave the item with no boxes to emit.
GridItemLayout zero_item(void*, const LayoutInput&, float available_width, float available_height,
                         bool, std::vector<LayoutBox>* boxes) {
    GridItemLayout layout;
    layout.width = std::max(0.0f, available_width);
    layout.height = std::max(0.0f, available_height);
    if (boxes != nullptr) {
        LayoutBox box;
        box.id = 0;
        box.bounds.width = layout.width;
        box.bounds.height = layout.height;
        boxes->push_back(box);
    }
    return layout;
}

// Builds a 3x2 grid container with one item carrying `line` on both axes and runs the engine
// directly, so a hang in the cursor pass surfaces here rather than in a whole layout. Returns true
// when the item was placed (the engine emits one box per item). Reaching the return proves the
// cursor pass terminated; test 5 also calls it with an unsatisfiable span.
bool place_one(const char* line) {
    LayoutInput container;
    container.id = 1;
    container.style = style({{"display", "grid"},
                             {"width", "300px"},
                             {"height", "100px"},
                             {"grid-template-columns", "1fr 1fr 1fr"},
                             {"grid-template-rows", "50px 50px"}});
    LayoutInput item;
    item.id = 2;
    item.style = style({{"grid-column", line}, {"grid-row", line}});
    container.children.push_back(std::move(item));

    const LayoutViewport viewport{300.0f, 100.0f};
    const GridItemLayouter layouter{&zero_item, nullptr};
    GridEngine grid(container, viewport, layouter);
    GridContentBox content;
    content.width = 300.0f;
    content.height = 100.0f;
    grid.run(content);

    std::vector<LayoutBox> boxes;
    grid.emit_boxes(0.0f, 0.0f, boxes);
    return boxes.size() == 1;
}

} // namespace

int main() {
    const LayoutEngine engine;
    const LayoutViewport viewport{300.0f, 300.0f};

    // 1. #1479: a `span 5` over three explicit columns terminates and is clamped to the grid. The
    //    item takes the first row, all three tracks; the next item follows on row 2. Before the fix
    //    the row-flow cursor reset to column 1 every iteration and never returned.
    const LayoutInput wide = node(1,
                                  style({{"display", "grid"},
                                         {"width", "300px"},
                                         {"height", "200px"},
                                         {"grid-template-columns", "repeat(3, 1fr)"},
                                         {"grid-template-rows", "50px 50px"}}),
                                  {node(2, style({{"grid-column", "span 5"}})), node(3, {})});
    const LayoutResult wide_result = engine.layout(wide, viewport);
    if (!expect(box_is(wide_result, 2, 0, 0, 300, 50), "span 5 clamps to the three columns") ||
        !expect(box_is(wide_result, 3, 0, 50, 100, 50), "the next item takes row 2, column 1")) {
        return 1;
    }

    // 2. #1479 in `column` flow: a `span 5` row over two explicit rows terminates and is clamped.
    const LayoutInput tall = node(10,
                                  style({{"display", "grid"},
                                         {"width", "100px"},
                                         {"height", "200px"},
                                         {"grid-template-columns", "100px 100px"},
                                         {"grid-template-rows", "50px 50px"},
                                         {"grid-auto-flow", "column"}}),
                                  {node(11, style({{"grid-row", "span 5"}})), node(12, {})});
    const LayoutResult tall_result = engine.layout(tall, viewport);
    if (!expect(box_is(tall_result, 11, 0, 0, 100, 100), "span 5 clamps to the two rows") ||
        !expect(box_is(tall_result, 12, 100, 0, 100, 50), "the next item starts column 2")) {
        return 2;
    }

    // 3. #1480: `span 100000` on both axes neither throws `bad_alloc` nor allocates 10^10 bytes.
    // The
    //    span is clamped to the implicit-grid cap, so the item covers the explicit 3x2 grid and the
    //    layout completes with the second item on the next free cell.
    const LayoutInput absurd =
        node(20,
             style({{"display", "grid"},
                    {"width", "300px"},
                    {"height", "200px"},
                    {"grid-template-columns", "repeat(3, 1fr)"},
                    {"grid-template-rows", "50px 50px"}}),
             {node(21, style({{"grid-column", "span 100000"}, {"grid-row", "span 100000"}})),
              node(22, {})});
    const LayoutResult absurd_result = engine.layout(absurd, viewport);
    const LayoutBox* absurd_first = find(absurd_result, 21);
    if (!expect(absurd_first != nullptr, "span 100000 produces a box") ||
        !expect(absurd_first->bounds.x == 0.0f && absurd_first->bounds.y == 0.0f,
                "span 100000 starts at the first cell") ||
        !expect(absurd_first->bounds.width <= 300.01f && absurd_first->bounds.height <= 200.01f,
                "span 100000 is clamped inside the grid")) {
        return 3;
    }
    // The clamped item covers both explicit rows across all three columns, so the next item takes
    // the first free cell below it (row 3).
    if (!expect(box_is(absurd_result, 22, 0, 100, 100, 100),
                "the item after a full-span item wraps below it")) {
        return 3;
    }

    // 4. A pinned hostile span (both lines definite) is clamped before `Occupancy::mark`, so the
    //    occupancy grid never grows past the cap either. `grid-column: 1 / span 100000` covers the
    //    three columns of row 1.
    const LayoutInput pinned = node(
        30,
        style({{"display", "grid"},
               {"width", "300px"},
               {"height", "200px"},
               {"grid-template-columns", "repeat(3, 1fr)"},
               {"grid-template-rows", "50px 50px"}}),
        {node(31, style({{"grid-column", "1 / span 100000"}, {"grid-row", "1"}})), node(32, {})});
    const LayoutResult pinned_result = engine.layout(pinned, viewport);
    if (!expect(box_is(pinned_result, 31, 0, 0, 300, 50), "a pinned span 100000 clamps to 3") ||
        !expect(box_is(pinned_result, 32, 0, 50, 100, 50), "the next item takes row 2")) {
        return 4;
    }

    // 5. The cursor pass run directly on the engine (bypassing the whole-layout helper) terminates
    //    for a hostile span. The loop's exit condition is written so that a span larger than the
    //    track count breaks out rather than wrapping forever, independent of the clamp.
    if (!expect(place_one("span 100000"), "the cursor pass terminates for a hostile span") ||
        !expect(place_one("span 5"), "the cursor pass terminates for a mild overspan")) {
        return 5;
    }

    // 6. The parse-time ceiling still accepts a huge span (it is clamped at layout) but rejects an
    //    integer past the grammar, so the parser and the engine agree on the bound.
    const auto huge = tessera::ui::style::parse_grid_line("span 100000");
    if (!expect(huge.valid && huge.span == 100000, "span 100000 is still valid grammar") ||
        !expect(!tessera::ui::style::parse_grid_line("span 100001").valid,
                "span above the ceiling is rejected")) {
        return 6;
    }

    tessera::testing::out() << "grid_limits: ok\n";
    return 0;
}
