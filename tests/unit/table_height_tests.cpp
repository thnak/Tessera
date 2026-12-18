// SPDX-License-Identifier: MIT
//
// Table heights (#1093, docs/design/table-layout.md section 5): an authored point or percentage
// `height` is the table box's (CSS 17.4), the captions come on top of it, and box-sizing reads
// percentage padding. Boxes are worked out by hand; cells have explicit sizes.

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
        tessera::testing::err() << "table_height: " << message << "\n";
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

LayoutInput cell(std::uint64_t id, const char* width, const char* height) {
    return node(id, {{"display", "table-cell"}, {"width", width}, {"height", height}});
}

LayoutInput row(std::uint64_t id, std::vector<LayoutInput> cells) {
    return node(id, {{"display", "table-row"}}, std::move(cells));
}

// A shrink-to-fit table in the page's flex column, as in table_layout_tests.
LayoutInput wrap(LayoutInput table) {
    LayoutInput holder = node(1,
                              {{"display", "flex"},
                               {"flex-direction", "column"},
                               {"align-items", "flex-start"},
                               {"width", "400px"}},
                              {});
    holder.children.push_back(std::move(table));
    return holder;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.01f;
}

bool box_is(const LayoutResult& result, std::uint64_t id, float x, float y, float width,
            float height) {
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

bool height_excludes_captions() {
    // CSS 17.4: `height` is the table box's; the wrapper adds the captions on top.
    const auto build = [](const char* extra_name, const char* extra_value) {
        LayoutInput table = node(200, {{"display", "table"},
                                       {"height", "80px"},
                                       {"padding-top", "3px"},
                                       {"padding-bottom", "3px"},
                                       {extra_name, extra_value}});
        table.children.push_back(node(210, {{"display", "table-caption"}, {"height", "12px"}}));
        table.children.push_back(node(
            230, {{"display", "table-caption"}, {"height", "8px"}, {"caption-side", "bottom"}}));
        table.children.push_back(row(220, {cell(221, "100px", "30px")}));
        return wrap(std::move(table));
    };
    const LayoutResult plain = run(build("x-none", "0"));
    // Content box: 80 + 6 padding; the row fills the content height.
    const bool plain_ok =
        expect(box_is(plain, 200, 0, 12, 100, 86), "table box is height + padding, no captions") &&
        expect(box_is(plain, 210, 0, 0, 100, 12), "top caption above") &&
        expect(box_is(plain, 230, 0, 98, 100, 8), "bottom caption below the table box") &&
        expect(box_is(plain, 221, 0, 15, 100, 80), "row fills the authored height");
    const LayoutResult border_box = run(build("box-sizing", "border-box"));
    return plain_ok &&
           expect(box_is(border_box, 200, 0, 12, 100, 80), "border-box height is the table box") &&
           expect(box_is(border_box, 230, 0, 92, 100, 8), "bottom caption after the table box") &&
           expect(box_is(border_box, 221, 0, 15, 100, 74), "row fills the content box");
}

LayoutInput percent_wrap(LayoutInput table, const char* holder_height) {
    // The table's percentage height resolves against the 200 px (or later 240 px) holder, itself
    // inside the page root with the viewport's 300 px height.
    LayoutInput holder = node(2,
                              {{"display", "flex"},
                               {"flex-direction", "column"},
                               {"align-items", "flex-start"},
                               {"width", "400px"},
                               {"height", holder_height}},
                              {});
    holder.children.push_back(std::move(table));
    return node(1,
                {{"display", "flex"},
                 {"flex-direction", "column"},
                 {"align-items", "flex-start"},
                 {"width", "400px"},
                 {"height", "300px"}},
                {std::move(holder)});
}

bool percentage_height_excludes_captions() {
    // CSS 17.4: `height: 50%` is the table box's height, 50% of the holder's 200 px content height
    // = 100 px, and the captions come on top of it rather than sharing the 100 px.
    const auto build = [](std::uint64_t base, bool border_box) {
        LayoutInput table = node(base, {{"display", "table"},
                                        {"height", "50%"},
                                        {"padding-top", "3px"},
                                        {"padding-bottom", "3px"},
                                        {"border-top-width", "2px"},
                                        {"border-top-style", "solid"},
                                        {"border-bottom-width", "2px"},
                                        {"border-bottom-style", "solid"}});
        if (border_box) {
            table.style.set("box-sizing", "border-box");
        }
        table.children.push_back(
            node(base + 10, {{"display", "table-caption"}, {"height", "12px"}}));
        table.children.push_back(
            node(base + 30,
                 {{"display", "table-caption"}, {"height", "8px"}, {"caption-side", "bottom"}}));
        table.children.push_back(row(base + 20, {cell(base + 21, "100px", "30px")}));
        return table;
    };
    const LayoutViewport viewport{400.0f, 300.0f};
    const LayoutEngine engine;
    const LayoutInput content_page = percent_wrap(build(400, false), "200px");
    const LayoutResult content_retained = engine.layout(content_page, viewport);
    const LayoutResult content_cold = engine.layout_subtree(content_page, 1, viewport);
    const LayoutInput border_page = percent_wrap(build(500, true), "200px");
    const LayoutResult border_retained = engine.layout(border_page, viewport);
    const LayoutResult border_cold = engine.layout_subtree(border_page, 1, viewport);
    bool ok =
        expect(box_is(content_retained, 400, 0, 12, 100, 110),
               "content-box table box is 100 + padding and border, below the caption") &&
        expect(box_is(content_retained, 410, 0, 0, 100, 12), "top caption above the table box") &&
        expect(box_is(content_retained, 421, 0, 17, 100, 100), "row fills the resolved content") &&
        expect(box_is(content_retained, 430, 0, 122, 100, 8),
               "bottom caption below the table box") &&
        expect(box_is(content_retained, 2, 0, 0, 400, 200), "holder height") &&
        expect(box_is(border_retained, 500, 0, 12, 100, 100),
               "border-box table box is 50% of the holder") &&
        expect(box_is(border_retained, 510, 0, 0, 100, 12), "border-box top caption") &&
        expect(box_is(border_retained, 521, 0, 17, 100, 90),
               "border-box row fills height minus padding and border") &&
        expect(box_is(border_retained, 530, 0, 112, 100, 8), "border-box bottom caption") &&
        expect(box_is(content_cold, 400, 0, 12, 100, 110), "cold path agrees") &&
        expect(box_is(border_cold, 521, 0, 17, 100, 90), "cold path border-box agrees");
    if (!ok) {
        return false;
    }
    // A holder height change re-resolves the percentage through the retained tree, on the fresh
    // and the in-place update paths.
    LayoutInput resized = percent_wrap(build(400, false), "240px");
    const LayoutResult updated = engine.layout(resized, viewport);
    const LayoutResult resized_cold = engine.layout_subtree(resized, 1, viewport);
    LayoutResult in_place;
    const LayoutEngine update_engine;
    update_engine.layout_update(in_place, resized, viewport);
    ok =
        expect(box_is(updated, 400, 0, 12, 100, 130), "percent height follows the new holder") &&
        expect(box_is(updated, 430, 0, 142, 100, 8), "bottom caption follows the table box") &&
        expect(box_is(updated, 421, 0, 17, 100, 120), "row fills the new content height") &&
        expect(box_is(resized_cold, 421, 0, 17, 100, 120), "cold path follows the holder height") &&
        expect(box_is(resized_cold, 400, 0, 12, 100, 130), "cold path table box") &&
        expect(box_is(in_place, 400, 0, 12, 100, 130), "layout_update first pass") &&
        expect(box_is(in_place, 421, 0, 17, 100, 120), "layout_update first pass cell");
    if (!ok) {
        return false;
    }
    update_engine.layout_update(in_place, resized, viewport);
    return expect(box_is(in_place, 400, 0, 12, 100, 130), "layout_update patched pass") &&
           expect(box_is(in_place, 430, 0, 142, 100, 8), "layout_update patched caption") &&
           expect(box_is(in_place, 421, 0, 17, 100, 120), "layout_update patched cell");
}

bool border_box_percentage_padding_height() {
    // `box-sizing: border-box` takes the resolved percentage padding (5% of the 400 px containing
    // block is 20 px per side) out of the authored height, for every side: 80 - 20 - 20 = 40 px of
    // content on top of which the caption sits.
    LayoutInput table = node(300, {{"display", "table"},
                                   {"box-sizing", "border-box"},
                                   {"height", "80px"},
                                   {"padding-top", "5%"},
                                   {"padding-bottom", "5%"}});
    table.children.push_back(node(310, {{"display", "table-caption"}, {"height", "12px"}}));
    table.children.push_back(row(320, {cell(321, "100px", "30px")}));
    const LayoutResult result = run(wrap(std::move(table)));
    return expect(box_is(result, 300, 0, 12, 100, 80), "border-box height is the table box") &&
           expect(box_is(result, 310, 0, 0, 100, 12), "caption above") &&
           expect(box_is(result, 321, 0, 32, 100, 40), "row fills the content box below padding");
}

} // namespace

int main() {
    return height_excludes_captions() && percentage_height_excludes_captions() &&
                   border_box_percentage_padding_height()
               ? 0
               : 1;
}
