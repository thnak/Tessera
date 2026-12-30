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
    LayoutInput container = box(2,
                                {{"display", "grid"},
                                 {"grid-template-columns", "400px 300px"},
                                 {"width", "700px"}},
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

} // namespace

int main() {
    bool ok = true;
    // The V-34 shape: the only child is out of flow, so nothing but the ratio gives a height.
    ok &= check({},
                item({}, {box(4, {{"position", "absolute"}, {"width", "100%"}, {"height", "100%"}})}),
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
    ok &= check({}, item({{"padding-left", "10px"},
                          {"padding-right", "10px"},
                          {"padding-top", "10px"},
                          {"padding-bottom", "10px"},
                          {"box-sizing", "border-box"}}),
                400.0f, 200.0f, 200.0f, "border-box padding");
    ok &= check({}, item({{"margin-left", "10px"},
                          {"margin-right", "10px"},
                          {"margin-top", "10px"},
                          {"margin-bottom", "10px"}}),
                380.0f, 190.0f, 210.0f, "margins");
    ok &= check({}, item({{"max-width", "100px"}}), 100.0f, 50.0f, 50.0f, "max-width");
    ok &= check({{"justify-items", "start"}}, item({}, {block(4, "50px", "10px")}), 50.0f, 25.0f,
                25.0f, "content width");
    return ok ? 0 : 1;
}
