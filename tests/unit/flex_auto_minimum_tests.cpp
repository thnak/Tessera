// SPDX-License-Identifier: MIT
//
// The automatic minimum height of a flex item in a column (CSS Flexbox 1 section 4.5): an item
// sized by its content does not shrink below it, so a wrapping row is not overlapped by the next
// sibling. Every expected box here was measured in Chromium.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cmath>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::style::ComputedStyle;

int failures = 0;

using Values = std::initializer_list<std::pair<const char*, const char*>>;

ComputedStyle style(Values values) {
    ComputedStyle result;
    result.set("display", "flex");
    result.set("flex-shrink", "1");
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    return result;
}

LayoutInput node(std::uint64_t id, ComputedStyle computed, std::vector<LayoutInput> children = {}) {
    return LayoutInput{id, std::move(computed), std::move(children), {}};
}

LayoutInput box(std::uint64_t id, const char* width, const char* height) {
    return node(id, style({{"width", width}, {"height", height}}));
}

void expect(const LayoutResult& result, std::uint64_t id, float y, float height,
            const char* message) {
    for (const LayoutBox& found : result.boxes) {
        if (found.id != id) {
            continue;
        }
        if (std::abs(found.bounds.y - y) > 0.01f ||
            std::abs(found.bounds.height - height) > 0.01f) {
            tessera::testing::err() << "FAIL: " << message << ": got y=" << found.bounds.y
                                    << " height=" << found.bounds.height << "\n";
            ++failures;
        }
        return;
    }
    tessera::testing::err() << "FAIL: " << message << ": no box\n";
    ++failures;
}

// A 100px wide column of the given height holding `first` then a 20px box that does not shrink.
LayoutResult column(const char* height, LayoutInput first) {
    const LayoutEngine engine;
    return engine.layout(
        node(1, style({{"flex-direction", "column"}, {"width", "100px"}, {"height", height}}),
             {std::move(first), node(90, style({{"height", "20px"}, {"flex-shrink", "0"}}))}),
        LayoutViewport{400.0f, 400.0f});
}

LayoutInput wrapping_row(Values extra = {}) {
    ComputedStyle computed = style({{"flex-wrap", "wrap"}});
    for (const auto& [property, value] : extra) {
        computed.set(property, value);
    }
    return node(2, std::move(computed), {box(3, "60px", "40px"), box(4, "60px", "40px")});
}

} // namespace

int main() {
    {
        const LayoutResult result = column("60px", wrapping_row());
        expect(result, 2, 0, 80, "a wrapping row keeps both lines");
        expect(result, 90, 80, 20, "the next sibling follows the row, not over it");
    }
    {
        const LayoutResult result = column("60px", wrapping_row({{"min-height", "0px"}}));
        expect(result, 2, 0, 40, "min-height: 0 opts out");
    }
    {
        const LayoutResult result =
            column("60px", wrapping_row({{"overflow-x", "hidden"}, {"overflow-y", "hidden"}}));
        expect(result, 2, 0, 40, "a clipping item has no automatic minimum");
    }
    {
        const LayoutResult result =
            column("60px", node(2, style({{"flex-direction", "column"}, {"height", "100px"}}),
                                {box(3, "60px", "30px")}));
        expect(result, 2, 0, 40, "a declared height still shrinks");
    }
    {
        const LayoutResult result =
            column("60px", node(2, style({{"flex-direction", "column"}, {"flex-grow", "1"}}),
                                {box(3, "60px", "90px")}));
        expect(result, 2, 0, 90, "flex: 1 1 auto with more content than room");
    }
    // `flex: 1` is a 0% basis, which a column of automatic height cannot resolve: the item takes
    // its content's height, with or without `min-height: 0`.
    for (const char* minimum : {"auto", "0px"}) {
        const LayoutEngine engine;
        const Values flexed = {{"flex-direction", "column"},
                               {"flex-grow", "1"},
                               {"flex-basis", "0%"},
                               {"min-width", "0px"}};
        ComputedStyle item = style(flexed);
        item.set("min-height", minimum);
        ComputedStyle leaf = item;
        leaf.set("display", "block");
        const LayoutResult result = engine.layout(
            node(1, style({{"display", "block"}}),
                 {node(5, style({{"flex-direction", "column"}, {"width", "200px"}}),
                       {box(6, "160px", "20px"), node(2, std::move(item), {box(3, "60px", "40px")}),
                        LayoutInput{8, std::move(leaf), {}, "text"}, box(90, "60px", "20px")})}),
            LayoutViewport{400.0f, 400.0f});
        expect(result, 2, 20, 40, "flex: 1 in an auto column is as tall as its content");
        expect(result, 8, 60, 19.2f, "a flex: 1 text is as tall as its line");
        expect(result, 90, 79.2f, 20, "the next sibling follows the flex: 1 items");
    }
    {
        // One `flex: 1` line under a label, as a fact stacked for a narrow window.
        const LayoutEngine engine;
        ComputedStyle text = style({{"flex-grow", "1"}, {"flex-basis", "0%"}});
        text.set("display", "block");
        const LayoutResult result =
            engine.layout(node(1, style({{"display", "block"}}),
                               {node(4, style({{"display", "block"}}),
                                     {node(5, style({{"flex-direction", "column"}}),
                                           {box(6, "160px", "20px"),
                                            LayoutInput{2, std::move(text), {}, "text"}})})}),
                          LayoutViewport{400.0f, 400.0f});
        expect(result, 2, 20, 19.2f, "the only flex: 1 item keeps its line");
        expect(result, 5, 0, 39.2f, "and the column counts it");
    }
    {
        // A `min-height` is not a definite height: each item keeps its content and they share what
        // is left (Chromium: 110 and 90).
        const Values flexed = {
            {"flex-direction", "column"}, {"flex-grow", "1"}, {"flex-basis", "0%"}};
        const LayoutEngine engine;
        const LayoutResult result = engine.layout(
            node(1, style({{"display", "block"}}),
                 {node(5, style({{"flex-direction", "column"}, {"min-height", "200px"}}),
                       {node(2, style(flexed), {box(3, "60px", "40px")}),
                        node(4, style(flexed), {box(6, "60px", "20px")})})}),
            LayoutViewport{400.0f, 400.0f});
        expect(result, 2, 0, 110, "content plus half the free space");
        expect(result, 4, 110, 90, "content plus half the free space");
    }
    return failures == 0 ? 0 : 1;
}
