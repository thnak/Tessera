// SPDX-License-Identifier: MIT
//
// `:focus-within` (issue #1306): selector parse and specificity, matching on a StyleNode, the
// `@supports selector()` answer, and the scene side: FocusManager keeps `FocusWithin` on the
// focused node and every ancestor and touches only the nodes whose answer changed.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/selector/selector.hpp"
#include "tessera/ui/style/selector/selector_match.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

using tessera::ui::Dirty;
using tessera::ui::FocusManager;
using tessera::ui::has_flag;
using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::has_state;
using tessera::ui::style::matches;
using tessera::ui::style::parse_selector_list;
using tessera::ui::style::PseudoState;
using tessera::ui::style::SceneStyleTree;
using tessera::ui::style::selector_supported;
using tessera::ui::style::specificity;
using tessera::ui::style::StyleNode;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "focus_within: " << message << "\n";
    }
    return condition;
}

bool matches_text(std::string_view text, const StyleNode& node) {
    const auto parsed = parse_selector_list(text);
    return parsed.ok && matches(parsed.list, node);
}

std::string_view color_of(SceneStyleTree& tree, const tessera::ui::style::CompiledStyleSheet& sheet,
                          const Node& node) {
    const ComputedStyle style = tree.compute(sheet, node);
    const auto value = style.find("color");
    return value != nullptr ? std::string_view(*value) : std::string_view{};
}

bool within(const Node& node) {
    return has_state(node.pseudo_state(), PseudoState::FocusWithin);
}

constexpr Dirty kAll = Dirty::Style | Dirty::Layout | Dirty::Paint | Dirty::Render;

// root -> panel_a -> {a1, a2}; root -> panel_b -> b1. Every leaf is focusable.
struct Scene {
    Node root{1};
    Node* panel_a = nullptr;
    Node* a1 = nullptr;
    Node* a2 = nullptr;
    Node* panel_b = nullptr;
    Node* b1 = nullptr;

    Scene() {
        root.set_bounds({0, 0, 400, 400});
        panel_a = &root.add_child(std::make_unique<Node>(2));
        a1 = &panel_a->add_child(leaf(3));
        a2 = &panel_a->add_child(leaf(4));
        panel_b = &root.add_child(std::make_unique<Node>(5));
        b1 = &panel_b->add_child(leaf(6));
    }

    static std::unique_ptr<Node> leaf(tessera::ui::NodeId id) {
        auto node = std::make_unique<Node>(id);
        node->set_focusable(true);
        node->set_bounds({0, 0, 40, 40});
        return node;
    }

    void clear_dirty() {
        for (Node* node : {&root, panel_a, a1, a2, panel_b, b1}) {
            node->clear_dirty(kAll);
        }
    }

    static bool style_dirty(const Node& node) {
        return has_flag(node.dirty(), Dirty::Style);
    }
};

bool parse_and_specificity() {
    const auto parsed = parse_selector_list(".panel:focus-within > button");
    const auto bare = parse_selector_list(":focus-within");
    return expect(parsed.ok && parsed.list.selectors.size() == 1, "parses") &&
           expect(parsed.list.selectors[0].compounds[0].pseudos[0].name == "focus-within",
                  "pseudo name") &&
           expect(specificity(parsed.list).classes == 2 && specificity(parsed.list).types == 1,
                  ".panel:focus-within > button is (0,2,1)") &&
           expect(specificity(bare.list).classes == 1 && specificity(bare.list).ids == 0,
                  ":focus-within counts as one class");
}

bool matcher_on_nodes() {
    StyleNode parent;
    parent.set_tag("div");
    StyleNode child;
    child.set_tag("input");
    child.parent = &parent;
    parent.children().push_back(&child);
    child.state = PseudoState::Focus | PseudoState::FocusWithin;
    parent.state = PseudoState::FocusWithin;
    StyleNode other;
    other.set_tag("div");
    return expect(matches_text("div:focus-within", parent), "ancestor matches") &&
           expect(matches_text("input:focus-within", child), "the focused node matches itself") &&
           expect(!matches_text("div:focus-within", other), "unrelated node does not match") &&
           expect(matches_text("div:not(:focus-within)", other), ":not(:focus-within)") &&
           expect(matches_text("div:focus-within > input:focus", child), "combined with :focus") &&
           expect(selector_supported(":focus-within"), "@supports selector(:focus-within)") &&
           expect(selector_supported("div:focus-within > input"), "@supports compound");
}

bool supports_block_applies() {
    Scene scene;
    const auto sheet = compile_stylesheet(R"(
@supports selector(:focus-within) { *:focus-within { background-color: red; } }
@supports not selector(:focus-within) { * { background-color: purple; } }
)");
    SceneStyleTree tree(scene.root);
    FocusManager manager;
    manager.set_root(scene.root);
    manager.request_focus(scene.a1);
    const auto bg = [&](const Node& node) {
        const ComputedStyle style = tree.compute(sheet, node);
        const auto value = style.find("background-color");
        return value != nullptr ? std::string_view(*value) : std::string_view{};
    };
    return expect(bg(*scene.panel_a) == "rgb(255, 0, 0)", "supports branch applies") &&
           expect(bg(*scene.panel_b) != "red" && bg(*scene.panel_b) != "purple",
                  "other panel unaffected");
}

bool bits_and_dirty_on_moves() {
    Scene scene;
    FocusManager manager;
    manager.set_root(scene.root);
    scene.clear_dirty();

    // First focus: the whole chain is new.
    if (!expect(manager.request_focus(scene.a1), "focus a1") ||
        !expect(within(*scene.a1) && within(*scene.panel_a) && within(scene.root),
                "chain carries FocusWithin") ||
        !expect(!within(*scene.a2) && !within(*scene.panel_b), "others do not") ||
        !expect(Scene::style_dirty(*scene.panel_a) && Scene::style_dirty(scene.root),
                "ancestors restyle on first focus")) {
        return false;
    }

    // Sibling move: shared ancestors keep their answer and stay clean.
    scene.clear_dirty();
    if (!expect(manager.request_focus(scene.a2), "focus a2") ||
        !expect(within(*scene.a2) && !within(*scene.a1), "bit moves between siblings") ||
        !expect(within(*scene.panel_a) && within(scene.root), "shared ancestors keep it") ||
        !expect(!Scene::style_dirty(*scene.panel_a), "panel_a not restyled on a sibling move") ||
        !expect(!Scene::style_dirty(scene.root), "root not restyled on a sibling move") ||
        !expect(Scene::style_dirty(*scene.a1) && Scene::style_dirty(*scene.a2),
                "both leaves restyle")) {
        return false;
    }

    // Cross-subtree move: only panel_a (lost) and panel_b (gained) change; root stays clean.
    scene.clear_dirty();
    if (!expect(manager.request_focus(scene.b1), "focus b1") ||
        !expect(!within(*scene.panel_a) && !within(*scene.a2), "old subtree clears") ||
        !expect(within(*scene.panel_b) && within(*scene.b1) && within(scene.root),
                "new subtree set") ||
        !expect(Scene::style_dirty(*scene.panel_a) && Scene::style_dirty(*scene.panel_b),
                "both panels restyle") ||
        !expect(!Scene::style_dirty(scene.root), "root not restyled across subtrees")) {
        return false;
    }

    // Re-requesting the focused node changes nothing.
    scene.clear_dirty();
    return expect(manager.request_focus(scene.b1), "refocus b1") &&
           expect(!Scene::style_dirty(*scene.panel_b) && !Scene::style_dirty(scene.root),
                  "refocus is a no-op for ancestors");
}

bool restyle_through_the_tree() {
    Scene scene;
    const auto sheet = compile_stylesheet(R"(
*:focus-within { color: red; }
*:not(:focus-within) { color: blue; }
)");
    SceneStyleTree tree(scene.root);
    FocusManager manager;
    manager.set_root(scene.root);
    if (!expect(color_of(tree, sheet, scene.panel_a[0]) == "rgb(0, 0, 255)", "idle is blue")) {
        return false;
    }
    manager.request_focus(scene.a1);
    if (!expect(color_of(tree, sheet, *scene.panel_a) == "rgb(255, 0, 0)", "panel_a red") ||
        !expect(color_of(tree, sheet, scene.root) == "rgb(255, 0, 0)", "root red") ||
        !expect(color_of(tree, sheet, *scene.panel_b) == "rgb(0, 0, 255)", "panel_b blue")) {
        return false;
    }
    manager.request_focus(scene.b1);
    return expect(color_of(tree, sheet, *scene.panel_a) == "rgb(0, 0, 255)",
                  "panel_a back to blue") &&
           expect(color_of(tree, sheet, *scene.panel_b) == "rgb(255, 0, 0)", "panel_b red") &&
           expect(color_of(tree, sheet, scene.root) == "rgb(255, 0, 0)", "root still red");
}

bool nested_focus() {
    // A focusable container with a focusable child: focusing the child lights the container
    // (without :focus on it); focusing the container does not light the child.
    Scene scene;
    scene.panel_a->set_focusable(true);
    FocusManager manager;
    manager.set_root(scene.root);
    manager.request_focus(scene.a1);
    if (!expect(within(*scene.panel_a) &&
                    !has_state(scene.panel_a->pseudo_state(), PseudoState::Focus),
                "container within, not focused")) {
        return false;
    }
    scene.clear_dirty();
    manager.request_focus(scene.panel_a);
    return expect(!within(*scene.a1), "child cleared when focus moves up") &&
           expect(within(*scene.panel_a) &&
                      has_state(scene.panel_a->pseudo_state(), PseudoState::Focus),
                  "container is focused and within") &&
           expect(within(scene.root), "root still within") &&
           expect(!Scene::style_dirty(scene.root), "root not restyled");
}

bool blur_clears_the_chain() {
    Scene scene;
    FocusManager manager;
    manager.set_root(scene.root);
    manager.request_focus(scene.a1);
    scene.clear_dirty();
    manager.clear_focus();
    if (!expect(!within(*scene.a1) && !within(*scene.panel_a) && !within(scene.root),
                "clear_focus clears the chain") ||
        !expect(Scene::style_dirty(scene.panel_a[0]) && Scene::style_dirty(scene.root),
                "ancestors restyle on blur")) {
        return false;
    }
    manager.request_focus(scene.b1);
    manager.reset();
    return expect(!within(*scene.panel_b) && !within(scene.root), "reset clears the chain");
}

bool removed_focus_target_unwinds() {
    Scene scene;
    FocusManager manager;
    manager.set_root(scene.root);
    manager.request_focus(scene.a1);
    auto removed = scene.panel_a->remove_child(*scene.a1);
    manager.request_focus(scene.b1);
    return expect(!within(*scene.panel_a), "surviving ancestor of a removed target clears") &&
           expect(within(*scene.panel_b) && within(scene.root), "new chain set");
}

} // namespace

int main() {
    if (!parse_and_specificity()) {
        return 1;
    }
    if (!matcher_on_nodes()) {
        return 2;
    }
    if (!supports_block_applies()) {
        return 3;
    }
    if (!bits_and_dirty_on_moves()) {
        return 4;
    }
    if (!restyle_through_the_tree()) {
        return 5;
    }
    if (!nested_focus()) {
        return 6;
    }
    if (!blur_clears_the_chain()) {
        return 7;
    }
    if (!removed_focus_target_unwinds()) {
        return 8;
    }
    return 0;
}
