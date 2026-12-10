// SPDX-License-Identifier: MIT
//
// A row or row-group border wider than its cells' own borders pushes the cells in (collapse model,
// issue #1093, docs/design/table-layout.md section 4). Boxes are worked out by hand; cells have
// explicit sizes, so nothing depends on a text measurer.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cmath>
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

using Props = std::initializer_list<std::pair<const char*, const char*>>;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "table_row_border: " << message << "\n";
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
                tessera::testing::err()
                    << "  box " << id << " got " << box.bounds.x << "," << box.bounds.y << " "
                    << box.bounds.width << "x" << box.bounds.height << "\n";
            }
            return matched;
        }
    }
    tessera::testing::err() << "  box " << id << " missing\n";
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

LayoutInput bordered_cell(std::uint64_t id) {
    return node(id, {{"display", "table-cell"},
                     {"box-sizing", "border-box"},
                     {"width", "40px"},
                     {"height", "20px"},
                     {"border-left-width", "1px"},
                     {"border-left-style", "solid"},
                     {"border-right-width", "1px"},
                     {"border-right-style", "solid"}});
}

LayoutInput two_cell_table(std::uint64_t id, const char* collapse, LayoutInput columns) {
    LayoutInput table = node(id, {{"display", "table"}, {"border-collapse", collapse}});
    table.children.push_back(std::move(columns));
    table.children.push_back(
        node(id + 1, {{"display", "table-row"}}, {bordered_cell(id + 2), bordered_cell(id + 3)}));
    return table;
}

bool column_border_pushes_cells() {
    // A `col` border wider than its cells' pushes them in, and the col answers with the column's
    // box (collapse model only) so paint can resolve its border (#1093).
    LayoutInput column = node(305, {{"display", "table-column"},
                                    {"border-left-width", "4px"},
                                    {"border-left-style", "solid"}});
    const LayoutResult one = run(wrap(two_cell_table(
        300, "collapse", node(310, {{"display", "table-column-group"}}, {std::move(column)}))));
    if (!expect(box_is(one, 300, 0, 0, 82, 20), "table grows by the column border") ||
        !expect(box_is(one, 302, 3, 0, 40, 20), "cell inset by col border minus its own") ||
        !expect(box_is(one, 303, 42, 0, 40, 20), "the other column is untouched") ||
        !expect(box_is(one, 305, 0, 0, 43, 20), "col box is its column") ||
        !expect(box_is(one, 310, 0, 0, 43, 20), "colgroup box is its columns")) {
        return false;
    }
    // A column group's right border sits on its last column only.
    std::vector<LayoutInput> pair;
    pair.push_back(node(325, {{"display", "table-column"}}));
    pair.push_back(node(326, {{"display", "table-column"}}));
    const LayoutResult group = run(wrap(two_cell_table(320, "collapse",
                                                       node(330,
                                                            {{"display", "table-column-group"},
                                                             {"border-right-width", "5px"},
                                                             {"border-right-style", "solid"}},
                                                            std::move(pair)))));
    if (!expect(box_is(group, 322, 0, 0, 40, 20), "first column not pushed") ||
        !expect(box_is(group, 323, 39, 0, 40, 20), "last column pushed by 4") ||
        !expect(box_is(group, 325, 0, 0, 40, 20), "first col box") ||
        !expect(box_is(group, 326, 39, 0, 44, 20), "last col box") ||
        !expect(box_is(group, 330, 0, 0, 83, 20), "group spans both columns")) {
        return false;
    }
    // The separate model gives columns no box and no push.
    const LayoutResult separate =
        run(wrap(two_cell_table(340, "separate",
                                node(350, {{"display", "table-column-group"}},
                                     {node(351, {{"display", "table-column"},
                                                 {"border-left-width", "4px"},
                                                 {"border-left-style", "solid"}})}))));
    return expect(box_is(separate, 351, 0, 0, 0, 0), "separate col stays a zero box") &&
           expect(box_is(separate, 342, 0, 0, 40, 20), "separate model does not push");
}

} // namespace

int main() {
    return row_border_pushes_cells() && column_border_pushes_cells() ? 0 : 1;
}
