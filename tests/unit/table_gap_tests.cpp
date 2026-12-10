// SPDX-License-Identifier: MIT
//
// Table layout gaps closed by issue #1049: baseline alignment of cells (docs/design/table-layout.md
// section 3). Text is measured by the engine's deterministic stub, so the expected positions are
// relative to a probe cell laid out the same way.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::style::ComputedStyle;

using Props = std::initializer_list<std::pair<const char*, const char*>>;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "table_gaps: " << message << "\n";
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

LayoutInput text_node(std::uint64_t id, Props values, std::string text) {
    LayoutInput result = node(id, values);
    result.set_text(std::move(text));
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

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.01f;
}

LayoutResult run(LayoutInput table) {
    std::vector<LayoutInput> children;
    children.push_back(std::move(table));
    const LayoutInput root = node(1,
                                  {{"display", "flex"},
                                   {"flex-direction", "column"},
                                   {"align-items", "flex-start"},
                                   {"width", "400px"}},
                                  std::move(children));
    return LayoutEngine{}.layout(root, LayoutViewport{400.0f, 300.0f});
}

// Two cells in one row: a tall one with 30px of padding above its text and a short one. With
// `baseline` the short cell's text lines up with the tall cell's; with `top` it does not.
LayoutResult baseline_row(const char* align) {
    LayoutInput tall = node(11,
                            {{"display", "table-cell"},
                             {"vertical-align", align},
                             {"padding-top", "30px"},
                             {"width", "60px"}},
                            {text_node(12, {}, "Hello")});
    LayoutInput small =
        node(21, {{"display", "table-cell"}, {"vertical-align", align}, {"width", "60px"}},
             {text_node(22, {}, "Hi")});
    std::vector<LayoutInput> cells;
    cells.push_back(std::move(tall));
    cells.push_back(std::move(small));
    std::vector<LayoutInput> rows;
    rows.push_back(node(10, {{"display", "table-row"}}, std::move(cells)));
    return run(node(2, {{"display", "table"}}, std::move(rows)));
}

bool baseline_alignment() {
    const LayoutResult top = baseline_row("top");
    const LayoutResult aligned = baseline_row("baseline");
    const LayoutBox* top_text = find(top, 22);
    const LayoutBox* tall_text = find(aligned, 12);
    const LayoutBox* small_text = find(aligned, 22);
    const LayoutBox* small_cell = find(aligned, 21);
    const LayoutBox* top_cell = find(top, 21);
    if (!expect(top_text && tall_text && small_text && small_cell && top_cell, "boxes present")) {
        return false;
    }
    // Top alignment: the short text starts at the cell top. Baseline: it sits level with the
    // tall cell's text, 30px down, and both cells still fill the row.
    return expect(near(top_text->bounds.y, 0.0f), "top aligned text starts at the row top") &&
           expect(near(small_text->bounds.y, tall_text->bounds.y),
                  "baseline-aligned texts of the same size share a line") &&
           expect(near(small_cell->bounds.height, top_cell->bounds.height),
                  "baseline alignment does not change the row height when the tall cell leads") &&
           expect(near(small_cell->bounds.y, 0.0f), "the cell box keeps the row top");
}

} // namespace

int main() {
    const bool ok = baseline_alignment();
    return ok ? 0 : 1;
}
