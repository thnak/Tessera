// SPDX-License-Identifier: MIT
//
// Container-query length units (`cqw`/`cqh`/`cqi`/`cqb`/`cqmin`/`cqmax`). The units resolve
// against the nearest eligible ancestor container's content box, never the viewport; with no
// eligible container the declaration is invalid and behaves as unset (stylesheet-v1 `@container`
// row). These tests cover the parser through `LayoutEngine`, the style engine's "this sheet uses
// container units" gate, and the settle tracker's size-change invalidation.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/container_query_tracker.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::layout::ContainerQueryTracker;
using tessera::ui::layout::ContainerUnits;
using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutReadModel;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "container_units: " << message << "\n";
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

LayoutInput node(std::uint64_t id, ComputedStyle computed, std::vector<LayoutInput> children = {},
                 ContainerUnits units = {}) {
    LayoutInput result{id, std::move(computed), std::move(children), {}};
    result.set_container_units(units);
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

bool box_is(const LayoutResult& result, std::uint64_t id, float width, float height) {
    const LayoutBox* box = find(result, id);
    if (box == nullptr || !near(box->bounds.width, width) || !near(box->bounds.height, height)) {
        tessera::testing::err() << "  box " << id << " expected " << width << "x" << height;
        if (box != nullptr) {
            tessera::testing::err() << " got " << box->bounds.width << "x" << box->bounds.height;
        }
        tessera::testing::err() << "\n";
        return false;
    }
    return true;
}

// cqw/cqh/cqi/cqb/cqmin/cqmax all scale by the container's content box; the writing mode is
// horizontal, so cqi is width and cqb is height.
int axes_and_min_max() {
    const LayoutEngine engine;
    const LayoutViewport viewport{800.0f, 600.0f};
    const ContainerUnits units{true, true, 200.0f, 100.0f};
    const LayoutInput root =
        node(1,
             style({{"display", "flex"},
                    {"flex-direction", "row"},
                    {"width", "600px"},
                    {"height", "400px"},
                    {"align-items", "flex-start"}}),
             {node(2, style({{"width", "50cqw"}, {"height", "50cqh"}}), {}, units),
              node(3, style({{"width", "25cqi"}, {"height", "25cqb"}}), {}, units),
              node(4, style({{"width", "20cqmin"}, {"height", "30cqmax"}}), {}, units)});
    const LayoutResult result = engine.layout(root, viewport);
    if (!expect(box_is(result, 2, 100.0f, 50.0f), "cqw is 1% of container width, cqh of height") ||
        !expect(box_is(result, 3, 50.0f, 25.0f), "cqi/cqb map to width/height") ||
        // cqmin = min(200, 100) * 20% = 20; cqmax = max(200, 100) * 30% = 60.
        !expect(box_is(result, 4, 20.0f, 60.0f), "cqmin/cqmax use the smaller/larger axis")) {
        return 1;
    }
    return 0;
}

// No eligible container means invalid at computed-value time. A viewport fallback would make the
// child 200 px wide here (25% of 800); it must stay auto instead.
int no_container_is_not_a_viewport_fallback() {
    const LayoutEngine engine;
    const LayoutViewport viewport{800.0f, 600.0f};
    const LayoutInput root = node(
        1, style({{"display", "flex"}, {"width", "600px"}, {"height", "400px"}}),
        {node(2, style({{"width", "25cqw"}, {"height", "10cqh"}, {"align-self", "flex-start"}}))});
    const LayoutResult result = engine.layout(root, viewport);
    if (!expect(box_is(result, 2, 0.0f, 0.0f),
                "a cq length without a container behaves as unset, not as the viewport")) {
        return 2;
    }
    return 0;
}

// An `inline-size` container contains its inline axis only, so the block-axis units (and the
// min/max that need both axes) are invalid there while the inline ones resolve.
int inline_size_container_has_only_the_inline_axis() {
    const LayoutEngine engine;
    const LayoutViewport viewport{800.0f, 600.0f};
    const ContainerUnits units{true, false, 200.0f, 100.0f};
    const LayoutInput root =
        node(1,
             style({{"display", "flex"},
                    {"width", "600px"},
                    {"height", "400px"},
                    {"align-items", "flex-start"}}),
             {node(2, style({{"width", "50cqw"}, {"height", "50cqh"}}), {}, units),
              node(3, style({{"width", "20cqmin"}, {"height", "10px"}}), {}, units)});
    const LayoutResult result = engine.layout(root, viewport);
    if (!expect(box_is(result, 2, 100.0f, 0.0f), "cqh is invalid on an inline-size container") ||
        !expect(box_is(result, 3, 0.0f, 10.0f), "cqmin needs both axes and is invalid too")) {
        return 3;
    }
    return 0;
}

// A node's own `cq*` lengths resolve against its nearest ancestor container, and a container node
// passes its own box to its descendants (that is the "nearest wins" chain, here expressed with the
// per-node units the host resolves from the layout input tree).
int container_itself_uses_the_ancestor() {
    const LayoutEngine engine;
    const LayoutViewport viewport{800.0f, 600.0f};
    const ContainerUnits outer{true, true, 300.0f, 150.0f};
    const ContainerUnits inner{true, true, 60.0f, 90.0f};
    const LayoutInput root =
        node(1,
             style({{"display", "flex"},
                    {"flex-direction", "column"},
                    {"width", "600px"},
                    {"height", "400px"},
                    {"align-items", "flex-start"}}),
             {node(2,
                   style({{"container-type", "size"},
                          {"display", "flex"},
                          {"width", "50cqw"},
                          {"height", "20cqh"},
                          {"align-items", "flex-start"}}),
                   {node(3, style({{"width", "50cqw"}, {"height", "10px"}}), {}, inner)}, outer)});
    const LayoutResult result = engine.layout(root, viewport);
    if (!expect(box_is(result, 2, 150.0f, 30.0f),
                "the container resolves against its ancestor, not itself") ||
        !expect(box_is(result, 3, 30.0f, 10.0f), "the descendant uses the nearest container")) {
        return 4;
    }
    return 0;
}

// A sheet that can resolve a `cq*` length has to open the settle loop even without `@container`:
// the unit reads a published size and must follow a container resize.
int stylesheet_reports_container_units() {
    const auto units_sheet = compile_stylesheet(".a { width: 50cqw; }");
    const auto uppercase_sheet = compile_stylesheet(".a { width: 50CQW; }");
    const auto percent_sheet = compile_stylesheet(".a { width: 50%; }");
    // A custom property holding the unit is a use too: `var()` substitutes it into the longhand.
    const auto custom_sheet = compile_stylesheet(":root { --w: 10cqh; } .a { width: var(--w); }");
    const auto keyframe_sheet =
        compile_stylesheet("@keyframes grow { from { width: 10cqw } to { width: 20cqmin } }");
    // An identifier that merely contains the letters is not a unit token.
    const auto word_sheet = compile_stylesheet(".a { font-family: cquixotic; }");
    if (!expect(units_sheet.has_container_units(), "cqw in a declaration") ||
        !expect(!units_sheet.has_container_queries(), "no @container rule") ||
        !expect(uppercase_sheet.has_container_units(), "units are case-insensitive") ||
        !expect(!percent_sheet.has_container_units(), "percent is not a container unit") ||
        !expect(custom_sheet.has_container_units(), "a custom property using cqh") ||
        !expect(keyframe_sheet.has_container_units(), "a keyframe using cq units") ||
        !expect(!word_sheet.has_container_units(), "cquixotic is an identifier, not a unit")) {
        return 5;
    }
    return 0;
}

int has_style_dirty(const Node& node) {
    return tessera::ui::has_flag(node.dirty(), Dirty::Style) ? 1 : 0;
}

// A container resize must mark its descendants style-dirty when the sheet uses `cq*`, even though
// no `@container` condition crossed; that is what makes the unit follow the new size in the same
// settle round. Without units (or without a size change) the old crossed-condition rule stands.
int tracker_invalidates_on_container_resize() {
    Node root{1};
    Node* box = &root.add_child(std::make_unique<Node>(2));
    Node* child = &box->add_child(std::make_unique<Node>(3));
    ContainerQueryTracker tracker;
    tracker.add(*box, false);
    LayoutReadModel model;
    const auto publish = [&model](float width) {
        LayoutResult layout{{LayoutBox{1, {0, 0, 1000, 500}}, LayoutBox{2, {0, 0, width, 200}},
                             LayoutBox{3, {0, 0, width, 50}}}};
        model.publish(layout, 1.0f);
    };

    publish(300.0f);
    const std::size_t first = tracker.update(model, {}, /*units_in_use=*/true);
    if (!expect(first == 1, "a container seen for the first time is styled once") ||
        !expect(has_style_dirty(*child) == 1, "its descendants are style-dirty")) {
        return 6;
    }
    child->clear_dirty(Dirty::All);

    const std::size_t same = tracker.update(model, {}, true);
    if (!expect(same == 0 && has_style_dirty(*child) == 0, "an unchanged size costs nothing")) {
        return 7;
    }

    publish(320.0f);
    const std::size_t resized = tracker.update(model, {}, true);
    if (!expect(resized == 1 && has_style_dirty(*child) == 1,
                "a resize moves a cq length, so the descendants are restyled")) {
        return 8;
    }
    child->clear_dirty(Dirty::All);

    // The same sheet without units: a resize inside one condition is not style work.
    publish(340.0f);
    if (!expect(tracker.update(model, {}, false) == 0 && has_style_dirty(*child) == 0,
                "without cq units a resize inside one condition is free")) {
        return 9;
    }

    // A `size` container also follows its block axis.
    ContainerQueryTracker block_tracker;
    block_tracker.add(*box, true);
    LayoutReadModel block_model;
    const auto publish_block = [&block_model](float height) {
        LayoutResult layout{{LayoutBox{1, {0, 0, 1000, 500}}, LayoutBox{2, {0, 0, 300, height}},
                             LayoutBox{3, {0, 0, 300, 50}}}};
        block_model.publish(layout, 1.0f);
    };
    publish_block(100.0f);
    (void)block_tracker.update(block_model, {}, true);
    child->clear_dirty(Dirty::All);
    publish_block(120.0f);
    if (!expect(block_tracker.update(block_model, {}, true) == 1 && has_style_dirty(*child) == 1,
                "a size container follows its height too")) {
        return 10;
    }
    return 0;
}

} // namespace

int main() {
    if (const int rc = axes_and_min_max(); rc != 0) {
        return rc;
    }
    if (const int rc = no_container_is_not_a_viewport_fallback(); rc != 0) {
        return rc;
    }
    if (const int rc = inline_size_container_has_only_the_inline_axis(); rc != 0) {
        return rc;
    }
    if (const int rc = container_itself_uses_the_ancestor(); rc != 0) {
        return rc;
    }
    if (const int rc = stylesheet_reports_container_units(); rc != 0) {
        return rc;
    }
    if (const int rc = tracker_invalidates_on_container_resize(); rc != 0) {
        return rc;
    }
    tessera::testing::out() << "container_units: ok\n";
    return 0;
}
