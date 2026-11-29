// SPDX-License-Identifier: MIT
//
// A row or row-group border wider than its cells' own borders pushes the cells in (collapse model,
// issue #1093, docs/design/table-layout.md section 4). Boxes are worked out by hand; cells have
// explicit sizes, so nothing depends on a text measurer.

#include "tessera/ui/layout/layout_engine.hpp"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <iostream>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;

using Props = std::initializer_list<std::pair<const char*, const char*>>;

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "table_row_border: " << message << "\n";
    }
    return condition;
}

LayoutInput node(std::uint64_t id, Props values, std::vector<LayoutInput> children = {}) {
    LayoutInput result;
    result.id = id;
    for (const auto& [property, value] : values) {
        result.style.set(property, value);
    }
    result.children = std::move(children);
    return result;
}

LayoutInput wrap(LayoutInput table) {
    std::vector<LayoutInput> children;
    children.push_back(std::move(table));
    return node(1,
                {{"display", "flex"},
                 {"flex-direction", "column"},
                 {"align-items", "flex-start"},
                 {"width", "400px"}},
                std::move(children));
}

bool box_is(const LayoutResult& result, std::uint64_t id, float x, float y, float width,
            float height) {
    const auto near = [](float lhs, float rhs) { return std::abs(lhs - rhs) <= 0.01f; };
    for (const LayoutBox& box : result.boxes) {
        if (box.id == id) {
            const bool matched = near(box.bounds.x, x) && near(box.bounds.y, y) &&
                                 near(box.bounds.width, width) && near(box.bounds.height, height);
            if (!matched) {
                std::cerr << "  box " << id << " got " << box.bounds.x << "," << box.bounds.y << " "
                          << box.bounds.width << "x" << box.bounds.height << "\n";
            }
            return matched;
        }
    }
    std::cerr << "  box " << id << " missing\n";
    return false;
}

LayoutResult run(const LayoutInput& root) {
    const LayoutEngine engine;
    return engine.layout(root, LayoutViewport{400.0f, 300.0f});
}

bool row_border_pushes_cells() {
    // A row border wider than its cells' own borders is the line that shows: the cells move in by
    // the difference instead of painting over it (#1093). The group border joins the same way.
    const auto bordered = [](std::uint64_t id) {
        return node(id, {{"display", "table-cell"},
                         {"box-sizing", "border-box"},
                         {"width", "40px"},
                         {"height", "20px"},
                         {"border-left-width", "1px"},
                         {"border-left-style", "solid"},
                         {"border-right-width", "1px"},
                         {"border-right-style", "solid"},
                         {"border-top-width", "1px"},
                         {"border-top-style", "solid"},
                         {"border-bottom-width", "1px"},
                         {"border-bottom-style", "solid"}});
    };
    LayoutInput table = node(100, {{"display", "table"}, {"border-collapse", "collapse"}});
    LayoutInput tall = node(110,
                            {{"display", "table-row"},
                             {"border-top-width", "4px"},
                             {"border-top-style", "solid"},
                             {"border-left-width", "3px"},
                             {"border-left-style", "solid"}},
                            {bordered(111)});
    table.children.push_back(std::move(tall));
    const LayoutResult pushed = run(wrap(std::move(table)));
    if (!expect(box_is(pushed, 100, 0, 0, 42, 23), "table grows by the push") ||
        !expect(box_is(pushed, 110, 0, 0, 42, 23), "row spans the slot") ||
        !expect(box_is(pushed, 111, 2, 3, 40, 20), "cell inset by row border minus its own")) {
        return false;
    }
    // A row border no wider than the cell's own changes nothing.
    LayoutInput thin = node(200, {{"display", "table"}, {"border-collapse", "collapse"}});
    thin.children.push_back(node(
        210, {{"display", "table-row"}, {"border-top-width", "1px"}, {"border-top-style", "solid"}},
        {bordered(211)}));
    const LayoutResult flat = run(wrap(std::move(thin)));
    return expect(box_is(flat, 211, 0, 0, 40, 20), "equal border does not push");
}

} // namespace

int main() {
    return row_border_pushes_cells() ? 0 : 1;
}
