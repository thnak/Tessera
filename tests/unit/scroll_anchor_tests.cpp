// SPDX-License-Identifier: MIT
//
// CSS Scroll Anchoring 1 (`overflow-anchor`, issue #1861): the registry grammar and @supports
// answer, the computed-style -> scene path, and the deterministic layout-time adjustment. The
// anchoring cases build a hand-written layout result, commit it, and then grow the content above
// the scrollport: the scroll offset must move by the same amount so the visible content stays put,
// `overflow-anchor: none` (on the container or on the anchor child) must leave the offset alone,
// and the top of the range is never anchored. Fixed boxes, no clock, no GPU.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/apply_layout.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll_anchor.hpp"
#include "tessera/ui/scene_style/scroll_style_sync.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::apply_scroll_anchor;
using tessera::ui::ElementKind;
using tessera::ui::Node;
using tessera::ui::OverflowAnchor;
using tessera::ui::probe_scroll_anchor;
using tessera::ui::ScrollAnchor;
using tessera::ui::layout::apply_layout;
using tessera::ui::layout::apply_layout_changes;
using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutResult;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::Declaration;
using tessera::ui::style::evaluate_supports;
using tessera::ui::style::parse_supports_condition;
using tessera::ui::style::PropertyRegistry;
using tessera::ui::style::SceneStyleTree;
using tessera::ui::style::StyleDiagnosticKind;
using tessera::ui::style::sync_scroll_style;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_anchor: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.001f;
}

LayoutBox box(std::uint64_t id, float y, float height) {
    LayoutBox result;
    result.id = id;
    result.bounds = {0.0f, y, 100.0f, height};
    return result;
}

// Root (1) > Scroll container (2) > three in-flow children (3, 4, 5), laid out top to bottom.
// The container is 100 px tall, so the first apply leaves content = the children's extent.
struct Scene {
    Scene() {
        root.set_bounds({0.0f, 0.0f, 200.0f, 200.0f});
        auto container_ptr = std::make_unique<Node>(2);
        container_ptr->set_element_kind(ElementKind::Scroll);
        container_ptr->set_scrollable_y(true);
        container = &root.add_child(std::move(container_ptr));
        top = &container->add_child(std::make_unique<Node>(3));
        middle = &container->add_child(std::make_unique<Node>(4));
        bottom = &container->add_child(std::make_unique<Node>(5));
    }

    // `top_height` is how tall the content above the viewport is in this commit.
    LayoutResult result(float top_height) const {
        LayoutResult laid_out;
        laid_out.boxes = {
            LayoutBox{1, {0.0f, 0.0f, 200.0f, 200.0f}, {}, {}},
            LayoutBox{2, {0.0f, 0.0f, 100.0f, 100.0f}, {}, {}},
            box(3, 0.0f, top_height),
            box(4, top_height, 100.0f),
            box(5, top_height + 100.0f, 100.0f),
        };
        return laid_out;
    }

    Node root{1};
    Node* container = nullptr;
    Node* top = nullptr;
    Node* middle = nullptr;
    Node* bottom = nullptr;
};

bool registry_grammar() {
    const PropertyRegistry registry;
    const auto* info = registry.find("overflow-anchor");
    if (!expect(info != nullptr && !info->inherited && info->initial == "auto",
                "overflow-anchor is a non-inherited auto property")) {
        return false;
    }
    for (const char* value : {"auto", "none"}) {
        const auto expanded = registry.expand(Declaration{"overflow-anchor", value, false, 4});
        if (!expect(expanded.diagnostics.empty() && expanded.declarations.size() == 1,
                    "an accepted overflow-anchor keyword keeps the declaration") ||
            !expect(expanded.declarations[0].offset == 4, "declaration offset is preserved")) {
            return false;
        }
    }
    for (const char* value : {"scroll", "auto none", "always"}) {
        const auto expanded = registry.expand(Declaration{"overflow-anchor", value, false, 9});
        if (!expect(expanded.declarations.empty(),
                    "an invalid overflow-anchor value drops the declaration") ||
            !expect(expanded.diagnostics.size() == 1 &&
                        expanded.diagnostics[0].kind == StyleDiagnosticKind::UnsupportedValue,
                    "an invalid overflow-anchor value reports UnsupportedValue") ||
            !expect(expanded.diagnostics[0].offset == 9, "diagnostic offset is preserved")) {
            return false;
        }
    }
    // A custom property is substituted later, so it must survive validation.
    const auto variable = registry.expand(Declaration{"overflow-anchor", "var(--x)", false, 0});
    return expect(variable.diagnostics.empty() && variable.declarations.size() == 1,
                  "a var() reference reaches computed-value substitution");
}

bool supports_grammar() {
    const PropertyRegistry registry;
    const auto supports = [&registry](std::string_view text) {
        const auto parsed = parse_supports_condition(text);
        return parsed.ok && evaluate_supports(parsed.condition, registry);
    };
    return expect(supports("(overflow-anchor: auto)"), "@supports accepts auto") &&
           expect(supports("(overflow-anchor: none)"), "@supports accepts none") &&
           expect(!supports("(overflow-anchor: always)"), "@supports rejects an unknown keyword");
}

bool style_reaches_the_node() {
    Node root(10);
    root.set_bounds({0, 0, 300, 300});
    auto styled_ptr = std::make_unique<Node>(11);
    styled_ptr->set_class_name("noanchor");
    Node& styled = root.add_child(std::move(styled_ptr));
    auto plain_ptr = std::make_unique<Node>(12);
    Node& plain = root.add_child(std::move(plain_ptr));

    const auto compiled = compile_stylesheet(".noanchor { overflow-anchor: none; }\n");
    SceneStyleTree tree(root);
    const auto result = sync_scroll_style(root, tree, compiled);
    if (!expect(result.changed == 1, "one node changes scroll style") ||
        !expect(styled.overflow_anchor() == OverflowAnchor::None,
                "overflow-anchor: none reaches the node") ||
        !expect(plain.overflow_anchor() == OverflowAnchor::Auto,
                "an unstyled node keeps the auto default")) {
        return false;
    }
    // A second sync changes nothing (and, in particular, does not store a slot on the plain node).
    SceneStyleTree second(root);
    return expect(sync_scroll_style(root, second, compiled).changed == 0,
                  "a steady scene reports no scroll style change");
}

// The core case: the content above the viewport grows by 50 px, so the scroll offset must grow by
// 50 px to keep the anchor (the middle child, at the scrollport top) visually where it was.
bool content_above_the_viewport_anchors() {
    Scene scene;
    const LayoutResult first = scene.result(100.0f);
    const auto applied = apply_layout(first, scene.root);
    if (!expect(applied.applied == 5, "the first apply writes every box") ||
        !expect(near(scene.container->content_height(), 300.0f),
                "content size is the children's extent") ||
        !expect(scene.container->set_scroll_offset(0.0f, 100.0f), "the container scrolls to 100") ||
        !expect(near(scene.middle->bounds().y, 100.0f), "middle starts at the content top")) {
        return false;
    }
    const ScrollAnchor probe = probe_scroll_anchor(*scene.container);
    if (!expect(probe.node == scene.middle, "the topmost visible child is the anchor") ||
        !expect(near(probe.visual_y, 0.0f), "the anchor sits at the scrollport top")) {
        return false;
    }

    // The content above the viewport grows 100 -> 150 px; the middle child moves down 50 px.
    const LayoutResult second = scene.result(150.0f);
    (void)apply_layout(second, scene.root);
    if (!expect(near(scene.middle->bounds().y, 150.0f),
                "the middle child moved with the content") ||
        !expect(near(scene.container->scroll_y(), 150.0f),
                "the scroll offset follows the anchor, keeping the visible content in place") ||
        !expect(near(scene.middle->bounds().y - scene.container->scroll_y(), 0.0f),
                "the anchor keeps its visual position at the scrollport top") ||
        !expect(near(scene.container->content_height(), 350.0f),
                "the content size grew with the child")) {
        return false;
    }
    return true;
}

bool none_on_the_container_disables() {
    Scene scene;
    (void)apply_layout(scene.result(100.0f), scene.root);
    (void)scene.container->set_scroll_offset(0.0f, 100.0f);
    scene.container->set_overflow_anchor(OverflowAnchor::None);

    (void)apply_layout(scene.result(150.0f), scene.root);
    return expect(near(scene.container->scroll_y(), 100.0f),
                  "overflow-anchor: none leaves the offset alone") &&
           expect(near(scene.middle->bounds().y - scene.container->scroll_y(), 50.0f),
                  "the visible content moves when anchoring is off");
}

bool none_on_the_anchor_disables() {
    Scene scene;
    (void)apply_layout(scene.result(100.0f), scene.root);
    (void)scene.container->set_scroll_offset(0.0f, 100.0f);
    // The anchor child opts out, so no other candidate is below the scrollport top.
    scene.middle->set_overflow_anchor(OverflowAnchor::None);

    (void)apply_layout(scene.result(150.0f), scene.root);
    return expect(near(scene.container->scroll_y(), 100.0f),
                  "an anchor child with overflow-anchor: none is not selected");
}

bool the_top_of_the_range_is_not_anchored() {
    Scene scene;
    (void)apply_layout(scene.result(100.0f), scene.root);
    if (!expect(scene.container->overflow_anchor() == OverflowAnchor::Auto,
                "the initial value is enabled")) {
        return false;
    }
    // At the top of the range there is no content above the viewport to keep stable.
    (void)apply_layout(scene.result(150.0f), scene.root);
    return expect(near(scene.container->scroll_y(), 0.0f),
                  "an unscrolled container is never anchored");
}

// The same adjustment through the incremental apply: only the changed child boxes are written.
bool incremental_apply_anchors() {
    Scene scene;
    (void)apply_layout(scene.result(100.0f), scene.root);
    (void)scene.container->set_scroll_offset(0.0f, 100.0f);

    LayoutResult second;
    second.boxes = scene.result(150.0f).boxes;
    second.changed_all = false;
    second.subtree_boxes = {5, 4, 1, 1, 1};
    second.changed = {2, 3, 4}; // the three children moved; the container and root did not
    std::vector<const Node*> resized;
    const auto applied = apply_layout_changes(second, scene.root, resized, true);
    return expect(applied.applied == 3, "the incremental apply writes only the changed boxes") &&
           expect(near(scene.container->scroll_y(), 150.0f), "the incremental apply anchors too") &&
           expect(near(scene.middle->bounds().y - scene.container->scroll_y(), 0.0f),
                  "the anchor keeps its visual position after an incremental apply");
}

// A direct check of the helpers: a non-scrollable node and the top of the range have no anchor.
bool probe_eligibility() {
    Node plain(30);
    plain.set_bounds({0, 0, 100, 100});
    auto child_ptr = std::make_unique<Node>(31);
    child_ptr->set_bounds({0, 0, 100, 100});
    (void)plain.add_child(std::move(child_ptr));
    if (!expect(probe_scroll_anchor(plain).node == nullptr, "a plain node has no anchor")) {
        return false;
    }
    Node scroller(32);
    scroller.set_bounds({0, 0, 100, 100});
    scroller.set_scrollable_y(true);
    scroller.set_content_size(100, 200);
    auto row_ptr = std::make_unique<Node>(33);
    row_ptr->set_bounds({0, 0, 100, 200});
    (void)scroller.add_child(std::move(row_ptr));
    if (!expect(probe_scroll_anchor(scroller).node == nullptr,
                "an unscrolled node has no anchor")) {
        return false;
    }
    (void)scroller.set_scroll_offset(0.0f, 50.0f);
    const ScrollAnchor probe = probe_scroll_anchor(scroller);
    if (!expect(probe.node != nullptr && near(probe.visual_y, -50.0f),
                "a straddling child is the anchor at its visual position")) {
        return false;
    }
    // A null probe applies nothing.
    apply_scroll_anchor(scroller, ScrollAnchor{});
    return expect(near(scroller.scroll_y(), 50.0f), "a null probe leaves the offset alone");
}

// Items inside a wrapper (`<Scroll><View>{rows}</View></Scroll>`): the wrapper's top never moves,
// so the anchor has to be found inside it.
bool anchors_inside_a_wrapper() {
    Node scroller(40);
    scroller.set_bounds({0, 0, 100, 100});
    scroller.set_scrollable_y(true);
    scroller.set_content_size(100, 400);
    Node& list = scroller.add_child(std::make_unique<Node>(41));
    list.set_bounds({0, 0, 100, 400});
    Node& above = list.add_child(std::make_unique<Node>(42));
    Node& seen = list.add_child(std::make_unique<Node>(43));
    above.set_bounds({0, 0, 100, 180});
    seen.set_bounds({0, 200, 100, 40});
    (void)scroller.set_scroll_offset(0.0f, 180.0f);
    const ScrollAnchor probe = probe_scroll_anchor(scroller);
    if (!expect(probe.node == &seen && near(probe.visual_y, 20.0f),
                "the first fully visible descendant is the anchor")) {
        return false;
    }
    above.set_bounds({0, 0, 100, 260});
    seen.set_bounds({0, 260, 100, 40});
    scroller.set_content_size(100, 460);
    apply_scroll_anchor(scroller, probe);
    return expect(near(scroller.scroll_y(), 240.0f), "the offset follows the nested anchor");
}

// The chat idiom: the messages opt out and a one-pixel sentinel after them is the only anchor, so
// a list scrolled to its end follows new messages.
bool a_chat_follows_its_end() {
    Node scroller(50);
    scroller.set_bounds({0, 0, 100, 100});
    scroller.set_scrollable_y(true);
    scroller.set_content_size(100, 301);
    Node& messages = scroller.add_child(std::make_unique<Node>(51));
    messages.set_bounds({0, 0, 100, 300});
    messages.set_overflow_anchor(OverflowAnchor::None);
    Node& end = scroller.add_child(std::make_unique<Node>(52));
    end.set_bounds({0, 300, 100, 1});
    (void)scroller.set_scroll_offset(0.0f, 201.0f);
    const ScrollAnchor probe = probe_scroll_anchor(scroller);
    if (!expect(probe.node == &end, "the sentinel is the anchor")) {
        return false;
    }
    messages.set_bounds({0, 0, 100, 350});
    end.set_bounds({0, 350, 100, 1});
    scroller.set_content_size(100, 351);
    apply_scroll_anchor(scroller, probe);
    return expect(near(scroller.scroll_y(), 251.0f), "the end stays in view");
}

// A zoomed container scrolls in scaled units; the anchor keeps its place on screen.
bool anchors_under_zoom() {
    Node scroller(60);
    scroller.set_bounds({0, 0, 100, 100});
    scroller.set_zoomable(true);
    scroller.set_content_size(100, 400);
    Node& above = scroller.add_child(std::make_unique<Node>(61));
    Node& seen = scroller.add_child(std::make_unique<Node>(62));
    above.set_bounds({0, 0, 100, 100});
    seen.set_bounds({0, 100, 100, 300});
    (void)scroller.set_zoom(2.0f);
    (void)scroller.set_scroll_offset(0.0f, 220.0f);
    const ScrollAnchor probe = probe_scroll_anchor(scroller);
    if (!expect(probe.node == &seen && near(probe.visual_y, -20.0f),
                "the anchor is measured on the scaled content")) {
        return false;
    }
    above.set_bounds({0, 0, 100, 150});
    seen.set_bounds({0, 150, 100, 300});
    scroller.set_content_size(100, 450);
    apply_scroll_anchor(scroller, probe);
    return expect(near(scroller.scroll_y(), 320.0f), "the scaled offset follows the anchor");
}

} // namespace

int main() {
    bool ok = true;
    ok = registry_grammar() && ok;
    ok = supports_grammar() && ok;
    ok = style_reaches_the_node() && ok;
    ok = content_above_the_viewport_anchors() && ok;
    ok = none_on_the_container_disables() && ok;
    ok = none_on_the_anchor_disables() && ok;
    ok = the_top_of_the_range_is_not_anchored() && ok;
    ok = incremental_apply_anchors() && ok;
    ok = probe_eligibility() && ok;
    ok = anchors_inside_a_wrapper() && ok;
    ok = a_chat_follows_its_end() && ok;
    ok = anchors_under_zoom() && ok;
    return ok ? 0 : 1;
}
