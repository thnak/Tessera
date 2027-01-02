// SPDX-License-Identifier: MIT

// A `Scroll`'s content size is its scrollable overflow, as a browser measures `scrollWidth` and
// `scrollHeight`. Every expected number is Chromium's for the same boxes: a 300x200
// `overflow: auto` block. A content size smaller than the box scrolls nothing, where a browser
// reports the box's own size.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/apply_layout.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <utility>
#include <vector>

namespace {

using tessera::ui::ElementKind;
using tessera::ui::Node;
using tessera::ui::layout::apply_layout;
using tessera::ui::layout::apply_layout_changes;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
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

// Root (1) > scroller (2) > `children`, the scroller's padding being `padding` on every side.
LayoutInput page(const char* padding, std::vector<LayoutInput> children) {
    LayoutInput scroller = box(2,
                               {{"display", "block"},
                                {"overflow-x", "auto"},
                                {"overflow-y", "auto"},
                                {"width", "300px"},
                                {"height", "200px"},
                                {"padding-left", padding},
                                {"padding-top", padding},
                                {"padding-right", padding},
                                {"padding-bottom", padding}},
                               std::move(children));
    return box(1, {{"display", "block"}}, {std::move(scroller)});
}

void build(Node& parent, const LayoutInput& input) {
    Node& node = parent.add_child(std::make_unique<Node>(input.id));
    if (input.id == 2) {
        node.set_element_kind(ElementKind::Scroll);
        node.set_scrollable_x(true);
        node.set_scrollable_y(true);
    }
    for (const LayoutInput& child : input.children) {
        build(node, child);
    }
}

struct Scene {
    explicit Scene(const LayoutInput& input) {
        build(root, input.children.front());
    }

    Node& scroller() {
        return *root.children().front();
    }

    Node root{1};
};

LayoutViewport viewport() {
    LayoutViewport result;
    result.width = 800.0f;
    result.height = 600.0f;
    return result;
}

bool check(const Node& node, float width, float height, const char* name) {
    if (std::fabs(node.content_width() - width) < 0.01f &&
        std::fabs(node.content_height() - height) < 0.01f) {
        return true;
    }
    tessera::testing::err() << "scroll_content: " << name << ": got " << node.content_width() << "x"
                            << node.content_height() << ", expected " << width << "x" << height
                            << '\n';
    return false;
}

bool run(const LayoutInput& input, float width, float height, const char* name) {
    Scene scene(input);
    apply_layout(LayoutEngine().layout(input, viewport()), scene.root);
    return check(scene.scroller(), width, height, name);
}

LayoutInput item(std::uint64_t id, const char* height) {
    return box(id, {{"display", "block"}, {"height", height}});
}

// A flex row of two 200px items that do not shrink: wider than the scroller it sits in.
LayoutInput wide_row(std::uint64_t id) {
    const Declarations cell{{"width", "200px"}, {"height", "50px"}, {"flex-shrink", "0"}};
    return box(id, {{"display", "flex"}}, {box(id + 1, cell), box(id + 2, cell)});
}

} // namespace

int main() {
    bool ok = true;

    ok &= run(page("0px", {item(3, "100px"), item(4, "100px"), item(5, "100px")}), 300.0f, 300.0f,
              "blocks stack");
    // The end padding follows the last in-flow child.
    ok &= run(page("20px", {item(3, "100px"), item(4, "100px")}), 340.0f, 240.0f, "end padding");
    // Items overflowing a block child scroll, with no end padding after the overflow.
    ok &= run(page("0px", {wide_row(3)}), 400.0f, 50.0f, "overflow of a child");
    ok &= run(page("10px", {wide_row(3)}), 410.0f, 70.0f, "overflow past the padding");
    ok &=
        run(page("10px", {box(3, {{"display", "block"}, {"height", "50px"}}, {item(4, "300px")})}),
            320.0f, 310.0f, "tall grandchild");
    ok &= run(page("0px", {box(3,
                               {{"display", "block"},
                                {"height", "50px"},
                                {"overflow-x", "hidden"},
                                {"overflow-y", "hidden"}},
                               {item(4, "300px")})}),
              300.0f, 50.0f, "a clipping child keeps its overflow");
    ok &= run(page("0px", {item(3, "50px"), box(4, {{"position", "absolute"},
                                                    {"top", "400px"},
                                                    {"left", "0px"},
                                                    {"width", "10px"},
                                                    {"height", "10px"}})}),
              300.0f, 410.0f, "out-of-flow child");

    // A child row's own end padding is not scrolled to: the row stays as wide as the scroller and
    // its items overflow it (Chromium scrollWidth 400).
    ok &= run(page("0px",
                   {box(3, {{"display", "flex"}, {"padding-right", "24px"}},
                        {box(4, {{"width", "200px"}, {"height", "50px"}, {"flex-shrink", "0"}}),
                         box(5, {{"width", "200px"}, {"height", "50px"}, {"flex-shrink", "0"}})})}),
              400.0f, 50.0f, "end padding of a child row");
    {
        // In a row scroller the same row is as wide as its content, so the padding is inside it
        // (Chromium scrollWidth 424).
        const Declarations cell{{"width", "200px"}, {"height", "50px"}, {"flex-shrink", "0"}};
        LayoutInput input = page(
            "0px", {box(3, {{"display", "flex"}, {"flex-shrink", "1"}, {"padding-right", "24px"}},
                        {box(4, cell), box(5, cell)})});
        input.children.front().style.set("display", "flex");
        ok &= run(input, 424.0f, 200.0f, "end padding of a row in a row scroller");
    }

    // The incremental apply reaches the same answer when only a grandchild changed.
    const auto nested = [](const char* height) {
        return page("10px",
                    {box(3, {{"display", "block"}, {"height", "50px"}}, {item(4, height)})});
    };
    Scene scene(nested("300px"));
    LayoutEngine engine;
    LayoutResult result;
    std::vector<const Node*> resized;
    engine.layout_update(result, nested("300px"), viewport());
    apply_layout_changes(result, scene.root, resized, false);
    ok &= check(scene.scroller(), 320.0f, 310.0f, "first apply");
    engine.layout_update(result, nested("500px"), viewport());
    ok &= !result.changed_all;
    apply_layout_changes(result, scene.root, resized, true);
    ok &= check(scene.scroller(), 320.0f, 510.0f, "grandchild grew");

    return ok ? 0 : 1;
}
