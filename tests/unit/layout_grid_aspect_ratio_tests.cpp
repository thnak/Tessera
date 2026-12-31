// SPDX-License-Identifier: MIT

// A grid item with `aspect-ratio` takes its height from its width. Every expected number is
// Chromium's for the same boxes.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutViewport;

using Declarations = std::initializer_list<std::pair<const char*, const char*>>;

LayoutInput box(std::uint64_t id, Declarations values, std::vector<LayoutInput> children = {}) {
    LayoutInput result;
    result.id = id;
    for (const auto& [property, value] : values) {
        result.style.set(property, value);
    }
    result.children = std::move(children);
    return result;
}

// The item (id 3) with `aspect-ratio: 2 / 1` plus `extra`.
LayoutInput item(Declarations extra, std::vector<LayoutInput> children = {}) {
    LayoutInput result = box(3, extra, std::move(children));
    result.style.set("display", "block");
    result.style.set("position", "relative");
    result.style.set("aspect-ratio", "2 / 1");
    return result;
}

LayoutInput block(std::uint64_t id, const char* width, const char* height) {
    return box(id, {{"display", "block"}, {"width", width}, {"height", height}});
}

// Lays out a 700px grid of columns 400px and 300px (`grid` adds to it) and checks the item's
// size and the grid's height.
bool check(Declarations grid, const LayoutInput& child, float width, float height,
           float grid_height, const char* name) {
    LayoutInput container =
        box(2, {{"display", "grid"}, {"grid-template-columns", "400px 300px"}, {"width", "700px"}},
            {child});
    for (const auto& [property, value] : grid) {
        container.style.set(property, value);
    }
    const LayoutInput root = box(1, {{"display", "block"}}, {container});
    LayoutViewport viewport;
    viewport.width = 800.0f;
    viewport.height = 600.0f;
    const auto result = LayoutEngine().layout(root, viewport);
    float got_width = -1.0f;
    float got_height = -1.0f;
    float got_grid = -1.0f;
    for (const auto& laid : result.boxes) {
        if (laid.id == 3) {
            got_width = laid.bounds.width;
            got_height = laid.bounds.height;
        } else if (laid.id == 2) {
            got_grid = laid.bounds.height;
        }
    }
    if (std::fabs(got_width - width) < 0.5f && std::fabs(got_height - height) < 0.5f &&
        std::fabs(got_grid - grid_height) < 0.5f) {
        return true;
    }
    tessera::testing::err() << "layout_grid_aspect_ratio: " << name << ": got " << got_width << "x"
                            << got_height << " in a grid " << got_grid << " tall, expected "
                            << width << "x" << height << " in " << grid_height << '\n';
    return false;
}

// V-34: the item (id 3) is a wrapper around a ratio box (id 4), in a parent of `parent` style
// 400px wide with a 100x20 sibling (id 5). Checks the wrapper, the box and the parent's height.
bool wrapped(Declarations parent, Declarations wrapper, float width, float height,
             float parent_height, const char* name) {
    LayoutInput ratio = box(4, {{"display", "block"}, {"width", "100%"}});
    ratio.style.set("aspect-ratio", "360 / 138");
    LayoutInput outer = box(3, wrapper, {std::move(ratio)});
    outer.style.set("display", "block");
    LayoutInput sibling = block(5, "100px", "20px");
    sibling.style.set("flex-shrink", "0");
    LayoutInput container = box(2, parent, {std::move(outer), std::move(sibling)});
    container.style.set("width", "400px");
    const LayoutInput root = box(1, {{"display", "block"}}, {std::move(container)});
    LayoutViewport viewport;
    viewport.width = 800.0f;
    viewport.height = 600.0f;
    const auto result = LayoutEngine().layout(root, viewport);
    bool ok = true;
    for (const auto& laid : result.boxes) {
        if (laid.id == 2) {
            ok = ok && std::fabs(laid.bounds.height - parent_height) < 0.5f;
        } else if (laid.id == 3 || laid.id == 4) {
            ok = ok && std::fabs(laid.bounds.width - width) < 0.5f &&
                 std::fabs(laid.bounds.height - height) < 0.5f;
        }
    }
    if (!ok) {
        tessera::testing::err() << "layout_grid_aspect_ratio: " << name << ": expected " << width
                                << "x" << height << " in " << parent_height << ", got";
        for (const auto& laid : result.boxes) {
            tessera::testing::err()
                << ' ' << laid.id << ':' << laid.bounds.width << 'x' << laid.bounds.height;
        }
        tessera::testing::err() << '\n';
    }
    return ok;
}

// A wrapping row of six 60x10 boxes, in a grid that aligns it to the start on both axes: the row
// is as tall as the lines at the width the item gets, not as its max-content line.
bool wrapping_item() {
    std::vector<LayoutInput> boxes;
    for (std::uint64_t id = 10; id < 16; ++id) {
        boxes.push_back(block(id, "60px", "10px"));
    }
    const LayoutInput row =
        box(3, {{"display", "flex"}, {"flex-direction", "row"}, {"flex-wrap", "wrap"}},
            std::move(boxes));
    const LayoutInput container = box(2,
                                      {{"display", "grid"},
                                       {"grid-template-columns", "300px 100px"},
                                       {"align-items", "start"},
                                       {"justify-items", "start"},
                                       {"width", "400px"}},
                                      {row});
    const LayoutInput root = box(1, {{"display", "block"}}, {container});
    LayoutViewport viewport;
    viewport.width = 800.0f;
    viewport.height = 600.0f;
    bool ok = true;
    for (const auto& laid : LayoutEngine().layout(root, viewport).boxes) {
        if (laid.id == 2 || laid.id == 3) {
            ok = ok && std::fabs(laid.bounds.height - 20.0f) < 0.5f;
        }
    }
    if (!ok) {
        tessera::testing::err() << "layout_grid_aspect_ratio: wrapping item: expected 20 tall\n";
    }
    return ok;
}

bool wrapped_shapes() {
    const Declarations grid{{"display", "grid"},
                            {"grid-template-columns", "minmax(0, 1fr) 100px"},
                            {"align-items", "start"}};
    const Declarations centred{{"display", "grid"},
                               {"grid-template-columns", "minmax(0, 1fr) 100px"},
                               {"align-items", "center"}};
    const Declarations both{{"display", "grid"},
                            {"grid-template-columns", "minmax(0, 1fr) 100px"},
                            {"align-items", "start"},
                            {"justify-items", "start"}};
    const Declarations row{
        {"display", "flex"}, {"flex-direction", "row"}, {"align-items", "flex-start"}};
    const Declarations column{
        {"display", "flex"}, {"flex-direction", "column"}, {"align-items", "flex-start"}};
    const Declarations flow{{"display", "block"}};
    bool ok = true;
    ok &= wrapped(grid, {{"width", "100%"}}, 300.0f, 115.0f, 115.0f, "grid, width 100%");
    ok &= wrapped(grid, {}, 300.0f, 115.0f, 115.0f, "grid, auto width");
    ok &= wrapped(grid, {{"width", "50%"}}, 150.0f, 57.5f, 57.5f, "grid, width 50%");
    ok &= wrapped(centred, {{"width", "100%"}}, 300.0f, 115.0f, 115.0f, "grid, centred");
    ok &= wrapped(both, {{"width", "100%"}}, 300.0f, 115.0f, 115.0f, "grid, both start");
    // The engine's bare default is `flex-shrink: 0`; the sheet's is CSS's 1.
    ok &=
        wrapped(row, {{"width", "100%"}, {"flex-shrink", "1"}}, 300.0f, 115.0f, 115.0f, "flex row");
    ok &= wrapped(column, {{"width", "100%"}}, 400.0f, 153.33f, 173.33f, "flex column");
    ok &= wrapped(flow, {{"width", "100%"}}, 400.0f, 153.33f, 173.33f, "block, width 100%");
    ok &= wrapped(flow, {}, 400.0f, 153.33f, 173.33f, "block, auto width");
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    // The V-34 shape: the only child is out of flow, so nothing but the ratio gives a height.
    ok &= check(
        {}, item({}, {box(4, {{"position", "absolute"}, {"width", "100%"}, {"height", "100%"}})}),
        400.0f, 200.0f, 200.0f, "only an absolute child");
    ok &= check({{"align-items", "start"}}, item({}), 400.0f, 200.0f, 200.0f, "align start");
    ok &= check({{"grid-template-rows", "300px"}}, item({}), 400.0f, 200.0f, 300.0f,
                "a fixed row does not stretch it");
    ok &= check({}, item({{"width", "200px"}}), 200.0f, 100.0f, 100.0f, "explicit width");
    ok &= check({}, item({{"height", "50px"}}), 100.0f, 50.0f, 50.0f, "width from height");
    ok &= check({}, item({}, {block(4, "10px", "500px")}), 400.0f, 500.0f, 500.0f,
                "taller content wins");
    const Declarations padding{{"padding-left", "10px"},
                               {"padding-right", "10px"},
                               {"padding-top", "10px"},
                               {"padding-bottom", "10px"}};
    ok &= check({}, item(padding), 400.0f, 210.0f, 210.0f, "content-box padding");
    ok &= check({},
                item({{"padding-left", "10px"},
                      {"padding-right", "10px"},
                      {"padding-top", "10px"},
                      {"padding-bottom", "10px"},
                      {"box-sizing", "border-box"}}),
                400.0f, 200.0f, 200.0f, "border-box padding");
    ok &= check({},
                item({{"margin-left", "10px"},
                      {"margin-right", "10px"},
                      {"margin-top", "10px"},
                      {"margin-bottom", "10px"}}),
                380.0f, 190.0f, 210.0f, "margins");
    ok &= check({}, item({{"max-width", "100px"}}), 100.0f, 50.0f, 50.0f, "max-width");
    ok &= check({{"justify-items", "start"}}, item({}, {block(4, "50px", "10px")}), 50.0f, 25.0f,
                25.0f, "content width");
    ok &= wrapped_shapes();
    ok &= wrapping_item();
    return ok ? 0 : 1;
}
