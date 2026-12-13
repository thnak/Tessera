// SPDX-License-Identifier: MIT
//
// A component host is `display: contents` by default (issue #1237, ADR-136), so flex-column
// sizing on the callee's root reaches through the host to the caller's parent: a growing root
// fills the row the host shrink-wrapped before (#1237's notes `Shell`). The scene here is built
// the way the cascade sees it — the host node's computed style carries the default — and laid
// out by the real engine against hand-derived boxes (docs/specs/grid-v1.md flex rules), with a
// no-default control proving the host box is what trapped the size.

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
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "component_host_layout: " << message << "\n";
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

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.01f;
}

bool box_is(const LayoutResult& result, std::uint64_t id, float x, float y, float width,
            float height) {
    const LayoutBox* box = find(result, id);
    const bool matched = box != nullptr && near(box->bounds.x, x) && near(box->bounds.y, y) &&
                         near(box->bounds.width, width) && near(box->bounds.height, height);
    if (!matched && box != nullptr) {
        tessera::testing::err() << "  box " << id << " expected " << x << "," << y << " " << width
                                << "x" << height << " got " << box->bounds.x << "," << box->bounds.y
                                << " " << box->bounds.width << "x" << box->bounds.height << "\n";
    }
    return matched;
}

// A contents host's declared flex factors travel to the real item below it (ParentFlex): Yoga
// lays the host's children out as the page's items, so a `flex-shrink: 0` the cascade aimed at the
// host (the `.page > *` shape in real sheets) has to land on the child or the child takes Yoga's
// default shrink - and with every item shrinkable past a definite container height, Yoga's
// freeze-out pass can collapse them to zero rather than overflowing. Control: without the host's
// declaration the items shrink to fit; an item that declares its own factor keeps it.
LayoutInput overflow_scene(bool host_declares, bool first_declares, bool second_declares) {
    ComputedStyle host_style = style({{"display", "contents"}});
    if (host_declares) {
        host_style.set("flex-shrink", "0");
    }
    // A hand-built style carries no registry defaults, so "declared" here is the `set` itself: an
    // item that declares `flex-shrink: 1` behaves as a cascaded item does, and one that declares
    // nothing takes Yoga's own default of no shrink.
    const auto item = [](bool declares) {
        ComputedStyle result = style({{"width", "200px"}, {"height", "80px"}});
        if (declares) {
            result.set("flex-shrink", "1");
        }
        return result;
    };
    return node(11,
                style({{"display", "flex"},
                       {"flex-direction", "column"},
                       {"width", "200px"},
                       {"height", "100px"}}),
                {node(12, std::move(host_style),
                      {node(13, item(first_declares)), node(14, item(second_declares))})});
}

// The #1237 shape: a 400x200 column page, a component host whose root is a growing column, and a
// fixed sibling below it. With the host at `display: contents` the grow reaches the page and the
// root (id 3) fills the 200px height minus the 50px sibling; the host's own box is zero. Without
// the default the host shrink-wraps the root at its content height (50px) and the page's free
// space is stranded outside the host.
LayoutInput scene(bool host_contents) {
    ComputedStyle host_style =
        style({{"display", host_contents ? "contents" : "flex"}, {"flex-direction", "column"}});
    return node(1,
                style({{"display", "flex"},
                       {"flex-direction", "column"},
                       {"width", "400px"},
                       {"height", "200px"}}),
                {node(2, std::move(host_style),
                      {node(3,
                            style({{"display", "flex"},
                                   {"flex-direction", "column"},
                                   {"flex-grow", "1"},
                                   {"min-height", "0px"}}),
                            {node(4, style({{"width", "100px"}, {"height", "50px"}}))})}),
                 node(5, style({{"width", "400px"}, {"height", "50px"}}))});
}

} // namespace

int main() {
    const LayoutEngine engine;
    const LayoutViewport viewport{400.0f, 200.0f};
    bool ok = true;

    const LayoutResult contents = engine.layout(scene(true), viewport);
    ok &= expect(box_is(contents, 2, 0, 0, 0, 0), "a contents host has no box of its own");
    ok &= expect(box_is(contents, 3, 0, 0, 400, 150),
                 "the growing root fills the page height through the host");
    ok &= expect(box_is(contents, 5, 0, 150, 400, 50), "the fixed sibling sits below the grow");

    const LayoutResult boxed = engine.layout(scene(false), viewport);
    ok &= expect(box_is(boxed, 2, 0, 0, 400, 50), "a boxed host shrink-wraps its root");
    ok &= expect(box_is(boxed, 3, 0, 0, 400, 50), "the boxed host traps the grow at content size");

    // The host's `flex-shrink: 0` reaches the items below it: both keep their 80px and the column
    // overflows its definite 100px instead of squeezing them.
    const LayoutResult held = engine.layout(overflow_scene(true, false, false), viewport);
    ok &=
        expect(box_is(held, 13, 0, 0, 200, 80), "the item under a shrink-0 host keeps its height");
    ok &= expect(box_is(held, 14, 0, 80, 200, 80), "the second item overflows below the first");
    // Without the host declaration both items declare the shrink themselves and share the 100px.
    const LayoutResult shrunk = engine.layout(overflow_scene(false, true, true), viewport);
    ok &= expect(box_is(shrunk, 13, 0, 0, 200, 50),
                 "without the declaration the items shrink to fit");
    ok &= expect(box_is(shrunk, 14, 0, 50, 200, 50), "the second item shrinks with the first");
    // An item's own declaration beats the inherited one: item 13 still shrinks (to 40px of the
    // 60px deficit it alone absorbs), item 14 keeps its height.
    const LayoutResult own = engine.layout(overflow_scene(true, true, false), viewport);
    ok &= expect(box_is(own, 13, 0, 0, 200, 20), "the item's own shrink beats the host's");
    ok &= expect(box_is(own, 14, 0, 20, 200, 80), "the undeclared sibling takes the host's shrink");

    return ok ? 0 : 1;
}
