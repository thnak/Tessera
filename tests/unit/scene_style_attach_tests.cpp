// SPDX-License-Identifier: MIT

// Attached stylesheets (ADR-141 section 2, issue #1805): a sheet attached to a subtree styles that
// subtree only, sorts after the global sheet at an equal key, lets the nearer attachment win a
// tie, resolves `:scope` to the attachment root, and attaching or detaching restyles only the
// subtree it names.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

using tessera::ui::Node;
using namespace tessera::ui::style;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "scene_style_attach: " << message << "\n";
    }
    return condition;
}

std::shared_ptr<const CompiledStyleSheet> sheet_of(std::string_view css) {
    return std::make_shared<const CompiledStyleSheet>(compile_stylesheet(css));
}

std::string value_of(const ComputedStyle& style, const char* property) {
    const auto value = style.find(property);
    return value != nullptr ? std::string(*value) : std::string{};
}

// page > (card > (title, panel > deep), other > title2)
struct Scene {
    Node page{1};
    Node* card = nullptr;
    Node* title = nullptr;
    Node* panel = nullptr;
    Node* deep = nullptr;
    Node* other = nullptr;
    Node* other_title = nullptr;

    Scene() {
        page.set_element_kind("View");
        card = &add(page, 2, "card");
        title = &add(*card, 3, "title");
        panel = &add(*card, 4, "panel");
        deep = &add(*panel, 5, "title");
        other = &add(page, 6, "other");
        other_title = &add(*other, 7, "title");
    }

    static Node& add(Node& parent, std::uint64_t id, const char* classes) {
        Node& child = parent.add_child(std::make_unique<Node>(id));
        child.set_element_kind("View");
        child.set_class_name(classes);
        return child;
    }
};

bool style_follows_attachment() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet(".title { color: black; margin-left: 1px; }");
    tree.begin_memo();
    bool ok = expect(value_of(tree.resolve(global, *scene.title), "color") == "rgb(0, 0, 0)",
                     "the global sheet styles the title");
    tree.end_memo();

    tree.attach_sheet(*scene.card, sheet_of(".title { color: red; }"));
    tree.begin_memo(true);
    ok = expect(value_of(tree.resolve(global, *scene.title), "color") == "rgb(255, 0, 0)",
                "an attached sheet beats the global one at an equal key") &&
         expect(value_of(tree.resolve(global, *scene.title), "margin-left") == "1px",
                "and the global declarations it does not override still apply") &&
         expect(value_of(tree.resolve(global, *scene.deep), "color") == "rgb(255, 0, 0)",
                "it reaches descendants of the root") &&
         expect(value_of(tree.resolve(global, *scene.other_title), "color") == "rgb(0, 0, 0)",
                "but not a node outside the attachment root") &&
         ok;
    tree.end_memo();

    tree.detach_sheet(*scene.card);
    tree.begin_memo(true);
    ok = expect(value_of(tree.resolve(global, *scene.title), "color") == "rgb(0, 0, 0)",
                "detaching restores the global style") &&
         ok;
    tree.end_memo();
    return ok;
}

// A global rule with higher specificity still wins; the attachment only wins the tie.
bool specificity_still_decides() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet("View.title { color: black; }");
    tree.attach_sheet(*scene.card, sheet_of(".title { color: red; }"));
    tree.begin_memo();
    const bool ok = expect(value_of(tree.resolve(global, *scene.title), "color") == "rgb(0, 0, 0)",
                           "the more specific global rule beats the attached one");
    tree.end_memo();
    return ok;
}

// Two nested attachments: the nearer root's sheet wins the tie (scope proximity).
bool proximity() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet("");
    // Attach the nearer one first, so attach order cannot be what decides it.
    tree.attach_sheet(*scene.panel, sheet_of(".title { color: blue; }"));
    tree.attach_sheet(*scene.card, sheet_of(".title { color: red; }"));
    tree.begin_memo();
    const bool ok =
        expect(value_of(tree.resolve(global, *scene.deep), "color") == "rgb(0, 0, 255)",
               "the nearer attachment wins") &&
        expect(value_of(tree.resolve(global, *scene.title), "color") == "rgb(255, 0, 0)",
               "a node under only the outer root takes the outer sheet");
    tree.end_memo();
    return ok;
}

// `:scope` is the attachment root, and a prelude-less `@scope { }` is the whole attached sheet.
bool scope_root() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet("");
    tree.attach_sheet(*scene.card, sheet_of(":scope { padding-left: 4px; }\n"
                                            "@scope { :scope > .panel { padding-left: 9px; } }\n"));
    tree.begin_memo();
    const bool ok = expect(value_of(tree.resolve(global, *scene.card), "padding-left") == "4px",
                           ":scope matches the attachment root") &&
                    expect(value_of(tree.resolve(global, *scene.panel), "padding-left") == "9px",
                           "and a child of it") &&
                    expect(value_of(tree.resolve(global, *scene.title), "padding-left") == "0",
                           "a descendant is not the scope root");
    tree.end_memo();
    return ok;
}

// --- Isolation boundary (ADR-141 section 3, issue #1806) --------------------------------------
// page > (unit[Card] > (inside[div.inside], part[span part=label], slot[span.slot]), outside[div])
struct BoundaryScene {
    Node page{10};
    Node* unit = nullptr;
    Node* inside = nullptr;
    Node* part = nullptr;
    Node* slot = nullptr;
    Node* outside = nullptr;

    BoundaryScene() {
        page.set_element_kind("View");
        page.set_class_name("page");
        unit = &add(page, 11, "View", "unit");
        unit->set_component_name("Card");
        inside = &add(*unit, 12, "div", "inside");
        part = &add(*unit, 13, "span", "");
        part->set_part("label");
        slot = &add(*unit, 14, "span", "slot");
        outside = &add(page, 15, "div", "outside");
    }

    static Node& add(Node& parent, std::uint64_t id, const char* kind, const char* classes) {
        Node& child = parent.add_child(std::make_unique<Node>(id));
        child.set_element_kind(kind);
        child.set_class_name(classes);
        return child;
    }
};

// Global rules stop at a boundary: they style the outer page but not the boundary root or its
// descendants; inherited properties, custom properties and theme tokens still cross. The unit's
// own sheet styles inside it and never leaks out; `:host`, `:host(<sel>)` and `::slotted(<sel>)`
// match through the boundary; an outer `::part()` still styles a part inside it.
bool isolation_boundary() {
    BoundaryScene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet(":root { --accent: blue; font-size: 20px; }\n"
                                           "div { color: red; padding-left: 3px; }\n"
                                           "Card.unit.unit { padding-left: 9px; }\n"
                                           "Card::part(label) { background-color: purple; }\n");
    tree.attach_sheet(*scene.unit,
                      sheet_of(":host { padding-left: 4px; }\n"
                               ":host(.unit) { padding-left: 7px; }\n"
                               ":host(.absent) { margin-left: 99px; }\n"
                               "* { padding-top: 6px; }\n"
                               "::slotted(.slot) { background-color: green; }\n"),
                      AttachmentKind::Boundary);
    tree.set_slotted(*scene.slot, true);
    tree.begin_memo();
    const ComputedStyle& unit = tree.resolve(global, *scene.unit);
    const ComputedStyle& inside = tree.resolve(global, *scene.inside);
    const ComputedStyle& outside = tree.resolve(global, *scene.outside);
    const ComputedStyle& slotted = tree.resolve(global, *scene.slot);
    const ComputedStyle& part = tree.resolve(global, *scene.part);
    const bool ok =
        expect(value_of(inside, "color") == "black",
               "a global selector does not reach a node inside the boundary") &&
        expect(value_of(inside, "padding-left") == "0",
               "a global non-inherited declaration does not reach inside the boundary") &&
        expect(value_of(outside, "color") == "rgb(255, 0, 0)" &&
                   value_of(outside, "padding-left") == "3px",
               "the same global selector still styles a node outside the boundary") &&
        expect(value_of(outside, "padding-top") == "0",
               "the unit's `*` rule does not leak outside the boundary") &&
        expect(value_of(inside, "padding-top") == "6px",
               "the unit's `*` rule styles its own content") &&
        expect(value_of(unit, "padding-left") == "7px",
               "`:host(<sel>)` matches the boundary root with higher specificity") &&
        expect(value_of(unit, "padding-left") != "9px",
               "a global selector does not match the boundary root") &&
        expect(value_of(unit, "margin-left") == "0",
               "`:host(<sel>)` does not match when the root lacks the argument") &&
        expect(value_of(inside, "font-size") == "20px",
               "an inherited property from outside crosses the boundary") &&
        expect(value_of(inside, "--accent") == "blue",
               "a custom property from outside crosses the boundary") &&
        expect(value_of(slotted, "background-color") == "rgb(0, 128, 0)",
               "`::slotted(<sel>)` styles app-provided content marked into the boundary") &&
        expect(value_of(inside, "background-color") == "transparent",
               "`::slotted(<sel>)` does not match the unit's own content") &&
        expect(value_of(part, "background-color") == "rgb(128, 0, 128)",
               "an outer `::part()` still styles a boundary's named part");
    tree.end_memo();
    return ok;
}

// A boundary root that is an ordinary element is isolated too: the global `div` rule would match
// it without the boundary, and must not.
bool boundary_root_blocks_global_selector() {
    Scene scene;
    scene.card->set_element_kind("div");
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet("div { color: red; }");
    tree.attach_sheet(*scene.card, sheet_of(""), AttachmentKind::Boundary);
    tree.begin_memo();
    const bool ok = expect(value_of(tree.resolve(global, *scene.card), "color") == "black",
                           "a global selector does not match the boundary root itself") &&
                    expect(value_of(tree.resolve(global, *scene.other), "color") == "black",
                           "a sibling not matched by the selector stays default");
    tree.end_memo();
    return ok;
}

// Theme-origin custom-property declarations cross even when the boundary root is the tree root.
bool theme_tokens_cross_boundary_root() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    tree.attach_sheet(*scene.card, sheet_of(".nothing { color: red; }"), AttachmentKind::Boundary);
    const auto theme = compile_stylesheet(":root { --tone: teal; }", Origin::Theme);
    tree.begin_memo();
    const bool ok = expect(value_of(tree.resolve(theme, *scene.card), "--tone") == "teal",
                           "a non-root boundary inherits theme tokens from its parent");
    tree.end_memo();
    // A boundary on the tree root still receives the theme-origin custom property directly.
    Scene root_scene;
    SceneStyleTree root_tree(root_scene.page);
    root_tree.attach_sheet(root_scene.page, sheet_of(".nothing { color: red; }"),
                           AttachmentKind::Boundary);
    root_tree.begin_memo();
    const bool themed =
        expect(value_of(root_tree.resolve(theme, root_scene.page), "--tone") == "teal",
               "theme-origin tokens cross a boundary on the tree root") &&
        expect(value_of(root_tree.resolve(theme, *root_scene.title), "--tone") == "teal",
               "and inherit into the bounded subtree");
    root_tree.end_memo();
    return ok && themed;
}

// Attaching restyles the subtree and nothing else.
bool invalidation_is_local() {
    Scene scene;
    SceneStyleTree tree(scene.page);
    const auto global = compile_stylesheet(".title { color: black; }");
    tree.begin_memo();
    for (Node* node : {&scene.page, scene.card, scene.title, scene.panel, scene.deep, scene.other,
                       scene.other_title}) {
        (void)tree.resolve(global, *node);
    }
    tree.end_memo();
    (void)tree.take_resolved();

    tree.attach_sheet(*scene.card, sheet_of(".title { color: red; }"));
    tree.begin_memo(true);
    for (Node* node : {&scene.page, scene.card, scene.title, scene.panel, scene.deep, scene.other,
                       scene.other_title}) {
        (void)tree.resolve(global, *node);
    }
    tree.end_memo();
    // card, title, panel and deep: the attachment subtree. page, other and other_title keep theirs.
    return expect(tree.take_resolved() == 4, "attaching recomputes only the attachment subtree");
}

} // namespace

int main() {
    return style_follows_attachment() && specificity_still_decides() && proximity() &&
                   scope_root() && invalidation_is_local() && isolation_boundary() &&
                   boundary_root_blocks_global_selector() && theme_tokens_cross_boundary_root()
               ? 0
               : 1;
}
