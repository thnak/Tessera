// SPDX-License-Identifier: MIT
//
// ADR-143 slice 9: the grid lanes formatting context (display: grid-lanes) through the context
// engine. The lane axis takes the columns template and its track sizing; items are measured once at
// their lane width and placed in the shortest lane (ties: earliest), ordered by `order` then source
// order, and the container's block size is the tallest lane end. Spanning, subgrid and dense
// packing are out of scope (ADR-143 section 7).

#include "context/context_engine.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace tessera::ui::layout;
using tessera::ui::layout::ctx::ContextEngine;
using tessera::ui::text::StubTextMeasurer;
using tessera::ui::text::TextMeasureCache;

using Props = std::initializer_list<std::pair<const char*, const char*>>;

int& failures() {
    static int count = 0;
    return count;
}

void check(bool condition, const char* message) {
    if (!condition) {
        ++failures();
        tessera::testing::err() << "grid_lanes_layout: FAILED: " << message << "\n";
    }
}

LayoutInput box(Props props, std::vector<LayoutInput> children, std::uint64_t id) {
    LayoutInput input;
    input.id = id;
    for (const auto& [property, value] : props) {
        input.style.set(property, value);
    }
    input.children = std::move(children);
    return input;
}

LayoutInput item(const char* height, std::uint64_t id) {
    return box({{"height", height}}, {}, id);
}

struct Harness {
    std::shared_ptr<const StubTextMeasurer> measurer = std::make_shared<StubTextMeasurer>();
    TextMeasureCache cache{measurer, 1024};
    ContextEngine engine{cache};
};

void expect_box(const LayoutResult& result, std::size_t index, float x, float y, float width,
                float height, const char* message) {
    if (index >= result.boxes.size()) {
        check(false, message);
        return;
    }
    const rhi::Rect& bounds = result.boxes[index].bounds;
    const bool same =
        bounds.x == x && bounds.y == y && bounds.width == width && bounds.height == height;
    if (!same) {
        tessera::testing::err() << "grid_lanes_layout: " << message << ": expected " << x << ","
                                << y << " " << width << "x" << height << " got " << bounds.x << ","
                                << bounds.y << " " << bounds.width << "x" << bounds.height << "\n";
    }
    check(same, message);
}

// Three equal lanes, one item each: every item starts at the lane's top and the container is as
// tall as one item.
void equal_heights() {
    Harness harness;
    const LayoutResult result =
        harness.engine.layout(box({{"display", "grid-lanes"},
                                   {"width", "300px"},
                                   {"min-height", "0px"},
                                   {"grid-template-columns", "100px 100px 100px"}},
                                  {item("40px", 2), item("40px", 3), item("40px", 4)}, 1),
                              LayoutViewport{300.0f, 200.0f});
    expect_box(result, 0, 0.0f, 0.0f, 300.0f, 40.0f, "container is one item tall");
    expect_box(result, 1, 0.0f, 0.0f, 100.0f, 40.0f, "first lane");
    expect_box(result, 2, 100.0f, 0.0f, 100.0f, 40.0f, "second lane");
    expect_box(result, 3, 200.0f, 0.0f, 100.0f, 40.0f, "third lane");
}

// The fourth item goes to the lane whose end is smallest, and the container is the tallest lane.
void mixed_heights() {
    Harness harness;
    const LayoutResult result = harness.engine.layout(
        box({{"display", "grid-lanes"},
             {"width", "300px"},
             {"min-height", "0px"},
             {"grid-template-columns", "100px 100px 100px"}},
            {item("40px", 2), item("80px", 3), item("60px", 4), item("30px", 5)}, 1),
        LayoutViewport{300.0f, 200.0f});
    expect_box(result, 0, 0.0f, 0.0f, 300.0f, 80.0f, "container is the tallest lane");
    expect_box(result, 1, 0.0f, 0.0f, 100.0f, 40.0f, "lane zero first item");
    expect_box(result, 2, 100.0f, 0.0f, 100.0f, 80.0f, "lane one item");
    expect_box(result, 3, 200.0f, 0.0f, 100.0f, 60.0f, "lane two item");
    expect_box(result, 4, 0.0f, 40.0f, 100.0f, 30.0f,
               "shortest-lane item below the first lane item");
}

// `column-gap` spaces the lanes; `row-gap` spaces the items stacked in a lane.
void gaps() {
    Harness harness;
    const LayoutResult result =
        harness.engine.layout(box({{"display", "grid-lanes"},
                                   {"width", "210px"},
                                   {"min-height", "0px"},
                                   {"grid-template-columns", "100px 100px"},
                                   {"column-gap", "10px"},
                                   {"row-gap", "5px"}},
                                  {item("40px", 2), item("60px", 3), item("30px", 4)}, 1),
                              LayoutViewport{300.0f, 200.0f});
    expect_box(result, 0, 0.0f, 0.0f, 210.0f, 75.0f, "container excludes the trailing row gap");
    expect_box(result, 1, 0.0f, 0.0f, 100.0f, 40.0f, "first column starts at zero");
    expect_box(result, 2, 110.0f, 0.0f, 100.0f, 60.0f, "column gap between the lanes");
    expect_box(result, 3, 0.0f, 45.0f, 100.0f, 30.0f, "row gap between stacked items");
}

// `repeat(auto-fill, ...)` derives the lane count from the container width; the extra item wraps
// into the shortest lane.
void auto_fill_lanes() {
    Harness harness;
    const LayoutResult result = harness.engine.layout(
        box({{"display", "grid-lanes"},
             {"width", "450px"},
             {"min-height", "0px"},
             {"grid-template-columns", "repeat(auto-fill, 100px)"},
             {"column-gap", "10px"}},
            {item("40px", 2), item("40px", 3), item("40px", 4), item("40px", 5), item("40px", 6)},
            1),
        LayoutViewport{450.0f, 200.0f});
    expect_box(result, 0, 0.0f, 0.0f, 450.0f, 80.0f, "container keeps its definite width");
    expect_box(result, 1, 0.0f, 0.0f, 100.0f, 40.0f, "auto-fill lane zero");
    expect_box(result, 2, 110.0f, 0.0f, 100.0f, 40.0f, "auto-fill lane one");
    expect_box(result, 3, 220.0f, 0.0f, 100.0f, 40.0f, "auto-fill lane two");
    expect_box(result, 4, 330.0f, 0.0f, 100.0f, 40.0f, "auto-fill lane three");
    expect_box(result, 5, 0.0f, 40.0f, 100.0f, 40.0f, "fifth item wraps to the shortest lane");
}

// Placement follows `order` then source order. `order` is an integer, so it is set typed: a raw
// string is an unsettled value the style resolver does not classify.
LayoutInput ordered_item(int order, std::uint64_t id) {
    LayoutInput input;
    input.id = id;
    input.style.set_typed(tessera::ui::style::PropertyId::Order,
                          tessera::ui::style::ComputedValue::number(static_cast<float>(order)));
    input.style.set("height", "20px");
    return input;
}

void order_then_source() {
    Harness harness;
    const LayoutResult result = harness.engine.layout(
        box({{"display", "grid-lanes"},
             {"width", "300px"},
             {"min-height", "0px"},
             {"grid-template-columns", "100px 100px 100px"}},
            {ordered_item(2, 2), ordered_item(1, 3), ordered_item(0, 4), ordered_item(0, 5)}, 1),
        LayoutViewport{300.0f, 200.0f});
    // Placement order is 4, 5 (order 0), 3 (order 1), 2 (order 2): the two order-0 items take
    // lanes zero and one, order 1 takes the empty lane two, and order 2 wraps to lane zero. Boxes
    // are emitted in that same order, so the index follows the placement order.
    expect_box(result, 1, 0.0f, 0.0f, 100.0f, 20.0f, "order 0 first source item in lane zero");
    expect_box(result, 2, 100.0f, 0.0f, 100.0f, 20.0f, "order 0 second source item in lane one");
    expect_box(result, 3, 200.0f, 0.0f, 100.0f, 20.0f, "order 1 takes the empty lane two");
    expect_box(result, 4, 0.0f, 20.0f, 100.0f, 20.0f, "order 2 wraps below lane zero");
}

// An absolutely positioned child is out of flow: it takes no lane and is positioned by its insets
// against the container (the same rule grid uses, ADR-143 section 6.3 delta D2).
void absolute_child_is_out_of_flow() {
    Harness harness;
    const LayoutResult result =
        harness.engine.layout(box({{"display", "grid-lanes"},
                                   {"width", "200px"},
                                   {"height", "100px"},
                                   {"position", "relative"},
                                   {"grid-template-columns", "100px 100px"}},
                                  {item("20px", 2),
                                   box({{"position", "absolute"},
                                        {"left", "5px"},
                                        {"top", "7px"},
                                        {"width", "30px"},
                                        {"height", "30px"}},
                                       {}, 3),
                                   item("20px", 4)},
                                  1),
                              LayoutViewport{200.0f, 100.0f});
    expect_box(result, 0, 0.0f, 0.0f, 200.0f, 100.0f, "container keeps its definite height");
    expect_box(result, 1, 0.0f, 0.0f, 100.0f, 20.0f, "first in-flow item in lane zero");
    expect_box(result, 2, 5.0f, 7.0f, 30.0f, 30.0f, "absolute child at its insets");
    expect_box(result, 3, 100.0f, 0.0f, 100.0f, 20.0f,
               "second in-flow item takes lane one, not the absolute's lane");
}

// The nesting the old track model could not do: a grid lanes container inside a grid track, and a
// grid inside a grid lanes item.
void nesting() {
    {
        Harness harness;
        const LayoutResult result = harness.engine.layout(
            box({{"display", "grid"},
                 {"width", "200px"},
                 {"min-height", "0px"},
                 {"grid-template-columns", "200px"},
                 {"grid-template-rows", "auto"}},
                {box({{"display", "grid-lanes"}, {"grid-template-columns", "100px 100px"}},
                     {item("30px", 3), item("30px", 4)}, 2)},
                1),
            LayoutViewport{300.0f, 200.0f});
        expect_box(result, 0, 0.0f, 0.0f, 200.0f, 30.0f, "grid row takes the lanes content height");
        expect_box(result, 1, 0.0f, 0.0f, 200.0f, 30.0f, "grid lanes inside the grid track");
        expect_box(result, 2, 0.0f, 0.0f, 100.0f, 30.0f, "inner lane zero");
        expect_box(result, 3, 100.0f, 0.0f, 100.0f, 30.0f, "inner lane one");
    }
    {
        Harness harness;
        const LayoutResult result =
            harness.engine.layout(box({{"display", "grid-lanes"},
                                       {"width", "200px"},
                                       {"min-height", "0px"},
                                       {"grid-template-columns", "100px 100px"}},
                                      {box({{"display", "grid"},
                                            {"grid-template-columns", "50px 50px"},
                                            {"grid-template-rows", "auto"}},
                                           {item("20px", 4), item("20px", 5)}, 2),
                                       item("10px", 6)},
                                      1),
                                  LayoutViewport{300.0f, 200.0f});
        expect_box(result, 0, 0.0f, 0.0f, 200.0f, 20.0f, "container is the tallest lane");
        expect_box(result, 1, 0.0f, 0.0f, 100.0f, 20.0f, "grid inside a lane fills its width");
        expect_box(result, 2, 0.0f, 0.0f, 50.0f, 20.0f, "inner grid first column");
        expect_box(result, 3, 50.0f, 0.0f, 50.0f, 20.0f, "inner grid second column");
        expect_box(result, 4, 100.0f, 0.0f, 100.0f, 10.0f, "second lane item");
    }
}

} // namespace

int main() {
    equal_heights();
    mixed_heights();
    gaps();
    auto_fill_lanes();
    order_then_source();
    absolute_child_is_out_of_flow();
    nesting();
    if (failures() != 0) {
        tessera::testing::err() << "grid_lanes_layout: " << failures() << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "grid_lanes_layout: ok\n";
    return 0;
}
