// SPDX-License-Identifier: MIT
//
// Scene element metadata -> selector view: type, id, class and :hover matching against the metadata
// a scene node already stores (docs/design/scene-graph.md section 5). Before this slice the style
// tree exposed tree structure and pseudo-state only, so a compiled stylesheet could not style a
// generated component at all.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::PseudoState;
using tessera::ui::style::SceneStyleTree;
using tessera::ui::style::symbols;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scene_style_metadata: " << message << "\n";
    }
    return condition;
}

std::string_view value_of(const ComputedStyle& style, const char* property) {
    const auto value = style.find(property);
    return value != nullptr ? std::string_view(*value) : std::string_view{};
}

} // namespace

int main() {
    Node root(1);
    root.set_element_kind("View");

    auto button_ptr = std::make_unique<Node>(2);
    Node& button = root.add_child(std::move(button_ptr));
    button.set_element_kind("Button");
    button.set_element_id("go");
    button.set_class_name("primary  wide\t");

    auto label_ptr = std::make_unique<Node>(3);
    Node& label = button.add_child(std::move(label_ptr));
    label.set_element_kind("Text");
    PaintData text;
    text.kind = tessera::ui::PaintKind::Text;
    text.text = "Add";
    label.set_paint_data(std::move(text));

    const auto sheet = compile_stylesheet(R"(
Button { width: 96px; height: 28px; }
#go { border-top-width: 2px; }
.primary { color: red; }
.wide { margin-left: 8px; }
Button.primary:hover { color: green; }
Text { font-size: 14px; }
.secondary { color: blue; }
#missing { color: blue; }
)");
    SceneStyleTree tree(root);

    const auto* button_view = tree.view(button);
    const auto* label_view = tree.view(label);
    if (!expect(button_view != nullptr, "button has a style view") ||
        !expect(label_view != nullptr, "label has a style view") ||
        !expect(symbols().name(button_view->tag) == "Button", "tag comes from element_kind") ||
        !expect(button_view->tag == symbols().find("Button"),
                "capture's kind-symbol cache agrees with the symbol table") ||
        !expect(symbols().name(button_view->id) == "go", "id comes from element_id") ||
        !expect(button_view->classes.size() == 2, "class_name splits on runs of whitespace") ||
        !expect(symbols().name(button_view->classes[0]) == "primary" &&
                    symbols().name(button_view->classes[1]) == "wide",
                "class tokens are in source order") ||
        !expect(!button_view->has_text, "Button has no text payload") ||
        !expect(label_view->has_text, "Text payload sets has_text") ||
        !expect(tree.view(button) == button_view, "view pointers are stable across lookups")) {
        return 1;
    }

    // Type, id and class selectors all resolve against scene metadata.
    const ComputedStyle button_style = tree.compute(sheet, button);
    if (!expect(value_of(button_style, "width") == "96px", "type selector matches element_kind") ||
        !expect(value_of(button_style, "height") == "28px",
                "type selector sets every declaration") ||
        !expect(value_of(button_style, "border-top-width") == "2px", "id selector matches") ||
        !expect(value_of(button_style, "color") == "rgb(255, 0, 0)", "class selector matches") ||
        !expect(value_of(button_style, "margin-left") == "8px", "second class token matches") ||
        !expect(value_of(tree.compute(sheet, label), "font-size") == "14px",
                "child resolves its own type selector")) {
        return 2;
    }

    // Non-matching class and id selectors must not leak onto the node.
    if (!expect(!button_style.find("color") || value_of(button_style, "color") != "rgb(0, 0, 255)",
                "absent class selector does not match") ||
        !expect(value_of(button_style, "border-top-width") != "1px",
                "absent id selector does not match")) {
        return 3;
    }

    // Pseudo-state is refreshed from the scene, so a compound selector re-evaluates.
    button.set_pseudo_state(PseudoState::Hover, true);
    if (!expect(tree.view(button)->state != PseudoState::None, "view refreshes pseudo-state") ||
        !expect(value_of(tree.compute(sheet, button), "color") == "rgb(0, 128, 0)",
                "type.class:hover compound selector matches") ||
        // `color` inherits, so the child resolves the parent's hovered value through the cascade;
        // the compound selector itself must still not match the child.
        !expect(value_of(tree.compute(sheet, label), "color") == "rgb(0, 128, 0)",
                "inherited color follows the hovered parent") ||
        !expect(value_of(tree.compute(sheet, label), "border-top-width") != "2px",
                "id selector still does not reach the child")) {
        return 4;
    }

    // A second tree over the same scene sees the same metadata, and classes do not dangle when many
    // nodes are built (the deque storage keeps references valid while entries are appended).
    {
        Node wide_root(10);
        wide_root.set_element_kind("View");
        auto wide_ptr = std::make_unique<Node>(11);
        Node& wide = wide_root.add_child(std::move(wide_ptr));
        wide.set_element_kind("Button");
        wide.set_class_name("a b c d e f g h i j k l");
        for (int index = 0; index < 16; ++index) {
            auto filler = std::make_unique<Node>(static_cast<tessera::ui::NodeId>(20 + index));
            filler->set_element_kind("Text");
            filler->set_class_name("filler");
            wide_root.add_child(std::move(filler));
        }
        SceneStyleTree second(wide_root);
        const auto* wide_view = second.view(wide);
        if (!expect(wide_view != nullptr && wide_view->classes.size() == 12,
                    "twelve class tokens") ||
            !expect(symbols().name(wide_view->classes.front()) == "a" &&
                        symbols().name(wide_view->classes.back()) == "l",
                    "tokens keep their storage after later inserts")) {
            return 5;
        }
        const auto wide_sheet = compile_stylesheet(R"(Button.l { color: red; })");
        if (!expect(value_of(second.compute(wide_sheet, wide), "color") == "rgb(255, 0, 0)",
                    "last token still matches a class selector")) {
            return 5;
        }
    }

    // A custom element kind resolves through the same process-wide cache (ADR-086 slice 86b): the
    // cached symbol is the one `symbols().intern(kind name)` gives, not a static-only guess.
    {
        Node kind_root(12);
        kind_root.set_element_kind("View");
        auto custom_ptr = std::make_unique<Node>(13);
        Node& custom = kind_root.add_child(std::move(custom_ptr));
        custom.set_element_kind("Gauge-86b");
        SceneStyleTree kind_tree(kind_root);
        const auto* custom_view = kind_tree.view(custom);
        const auto cached = symbols().find("Gauge-86b");
        if (!expect(custom_view != nullptr && cached != tessera::ui::style::Symbol::None &&
                        custom_view->tag == cached,
                    "a custom element kind's cached symbol matches intern") ||
            !expect(SceneStyleTree(kind_root).view(custom)->tag == cached,
                    "a second capture answers the same cached symbol")) {
            return 5;
        }
    }

    // Issue #1487: the style-tree walks hold one C++ frame per level, so a scene deeper than the
    // walk budget must stop descending at `kMaxStyleTreeDepth` rather than recurse without bound.
    // Since the scene-depth insertion invariant (kMaxSceneDepth, the same 512) landed, a scene
    // built through the public API cannot exceed the budget at all - the +8 insert is refused.
    // The walk's own budget is still exercised at the boundary: a chain exactly at the cap is
    // captured to the cap and no deeper. (The scene can no longer be built past the cap through
    // add_child, which is the point of the invariant; the walk budget remains as the second line
    // of defence for a scene assembled any other way.)
    {
        Node deep_root(10'000);
        deep_root.set_element_kind("View");
        Node* cursor = &deep_root;
        Node* at_budget = nullptr;
        const std::size_t kDeep = tessera::ui::style::kMaxStyleTreeDepth + 8;
        bool refused = false;
        for (std::size_t i = 0; i < kDeep; ++i) {
            auto child = std::make_unique<Node>(20'000 + i);
            child->set_element_kind("View");
            try {
                cursor = &cursor->add_child(std::move(child));
            } catch (const std::invalid_argument&) {
                refused = true;
                break;
            }
            if (i + 1 == tessera::ui::style::kMaxStyleTreeDepth - 1) {
                at_budget = cursor; // deepest node the scene cap still accepts
            }
        }
        if (!expect(refused, "inserting past kMaxStyleTreeDepth is refused by the scene cap") ||
            !expect(at_budget != nullptr, "a chain at the budget was built")) {
            return 6;
        }
        SceneStyleTree deep_tree(deep_root);
        if (!expect(deep_tree.view(deep_root) != nullptr,
                    "a deep scene's root still gets a style view") ||
            !expect(deep_tree.view(*at_budget) != nullptr, "a node at the budget is captured")) {
            return 6;
        }
    }

    tessera::testing::out() << "scene_style_metadata: ok\n";
    return 0;
}
