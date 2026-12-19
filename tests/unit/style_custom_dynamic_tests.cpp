// SPDX-License-Identifier: MIT

// Dynamic style values through CSS custom properties (ADR-113, issue #1534): a generated component
// writes `style={{"--w": width}}` as one inline custom property per update, and the stylesheet
// consumes it with `width: var(--w)`. This pins the two halves the engine owns: the write marks
// the style domain only when the value really changed, and the new value reaches a descendant (any
// depth, through inheritance) at computed-value time.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace {

namespace style = tessera::ui::style;
namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "style_custom_dynamic: " << message << "\n";
        ++failures;
    }
}

void check_value(const style::ComputedStyle& computed, std::string_view property,
                 std::string_view expected, std::string_view message) {
    const auto value = computed.find(property);
    if (value == nullptr || *value != expected) {
        tessera::testing::err() << "style_custom_dynamic: " << message << " (" << property << " = "
                                << (value == nullptr ? "<absent>" : *value) << ", expected "
                                << expected << ")\n";
        ++failures;
    }
}

bool style_dirty(const ui::Node& node) {
    return (node.dirty() & ui::Dirty::Style) != ui::Dirty::Clean;
}

bool subtree_style_dirty(const ui::Node& node) {
    return (node.subtree_dirty() & ui::Dirty::Style) != ui::Dirty::Clean;
}

// root > card (--w) > row > fill (.fill consumes --w)
struct Tree {
    ui::Node root{1};
    ui::Node* card = nullptr;
    ui::Node* row = nullptr;
    ui::Node* fill = nullptr;

    Tree() {
        root.set_element_kind("View");
        card = &root.add_child(std::make_unique<ui::Node>(2));
        card->set_element_kind("View");
        row = &card->add_child(std::make_unique<ui::Node>(3));
        row->set_element_kind("View");
        fill = &row->add_child(std::make_unique<ui::Node>(4));
        fill->set_element_kind("View");
        fill->set_class_name("fill");
    }
};

const char* const kSheet = ".fill { width: var(--w); height: var(--h, 5px); }\n"
                           ".fill:hover { opacity: var(--o, 1); }\n";

// The value written on an ancestor reaches a descendant two levels down, a bare number is kept as
// written (the engine reads a unitless length as px), and an unset property takes the fallback.
void test_value_reaches_descendant() {
    Tree tree;
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(kSheet);
    check(tree.card->set_inline_style_text("--w", "120"), "the custom property is accepted");
    style::SceneStyleTree styles(tree.root);
    const style::ComputedStyle computed = styles.compute(sheet, *tree.fill);
    check_value(computed, "width", "120", "var(--w) sees the ancestor's inline value");
    check_value(computed, "height", "5px", "an unset custom property takes the fallback");
    check_value(computed, "--w", "120", "the custom property inherits to the descendant");
}

// A change restyles through the same path: the descendant resolves the new value, and a node's
// own inline custom property shadows the ancestor's for its subtree.
void test_change_and_shadowing() {
    Tree tree;
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(kSheet);
    check(tree.card->set_inline_style_text("--w", "120"), "initial value accepted");
    {
        style::SceneStyleTree styles(tree.root);
        check_value(styles.compute(sheet, *tree.fill), "width", "120", "initial width");
    }
    check(tree.card->set_inline_style_text("--w", "80"), "the changed value is accepted");
    {
        style::SceneStyleTree styles(tree.root);
        check_value(styles.compute(sheet, *tree.fill), "width", "80", "the new value is read");
    }
    check(tree.row->set_inline_style_text("--w", "40%"), "a nearer declaration is accepted");
    {
        style::SceneStyleTree styles(tree.root);
        check_value(styles.compute(sheet, *tree.fill), "width", "40%", "the nearer value wins");
    }
}

// Dirty-flag awareness: restating the stored value is free (no Style mark, so a static frame stays
// idle), a real change marks the node and its ancestors' summaries, and the paint/layout split is
// the style diff's job afterwards, not the write's.
void test_dirty_marks() {
    Tree tree;
    check(tree.card->set_inline_style_text("--w", "120"), "initial value accepted");
    tree.root.clear_subtree_dirty(ui::Dirty::All);
    check(!style_dirty(*tree.card), "the fixture starts clean");

    check(tree.card->set_inline_style_text("--w", "120"), "restating the value is accepted");
    check(!style_dirty(*tree.card), "restating the same value marks nothing");
    check(!subtree_style_dirty(tree.root), "restating the same value leaves the root clean");

    check(tree.card->set_inline_style_text("--w", "121"), "a changed value is accepted");
    check(style_dirty(*tree.card), "a changed value marks the writing node");
    check(subtree_style_dirty(tree.root), "the root's summary carries the style mark");

    tree.root.clear_subtree_dirty(ui::Dirty::All);
    check(tree.card->remove_inline_style("--w"), "the property can be removed");
    check(style_dirty(*tree.card), "removing the property marks the node");
}

} // namespace

int main() {
    test_value_reaches_descendant();
    test_change_and_shadowing();
    test_dirty_marks();
    if (failures != 0) {
        tessera::testing::err() << failures << " style_custom_dynamic checks failed\n";
        return 1;
    }
    tessera::testing::out() << "style_custom_dynamic tests passed\n";
    return 0;
}
