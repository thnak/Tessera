// SPDX-License-Identifier: MIT

// var() resolution end to end (stylesheet-v1 section 9): the compiled stylesheet resolves theme
// tokens through the cascade and inheritance, a shorthand expands before substitution, and an
// inline declaration resolves against cascade and inline custom properties, falling back to
// `unset` semantics when a reference cannot resolve.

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
        tessera::testing::err() << "style_var: " << message << "\n";
        ++failures;
    }
}

void check_value(const style::ComputedStyle& computed, std::string_view property,
                 std::string_view expected, std::string_view message) {
    const auto value = computed.find(property);
    if (value == nullptr || *value != expected) {
        tessera::testing::err() << "style_var: " << message << " (" << property << " = "
                                << (value == nullptr ? "<absent>" : *value) << ", expected "
                                << expected << ")\n";
        ++failures;
    }
}

void attach(style::StyleNode& parent, style::StyleNode& child) {
    child.parent = &parent;
    parent.children().push_back(&child);
}

// The cascade resolves a theme token for a descendant and a shorthand expands to longhands before
// substitution, so `padding: var(--gap)` reaches all four sides.
void test_cascade_and_inheritance() {
    style::StyleNode root;
    root.set_tag("root");
    root.set_id("app");
    style::StyleNode card;
    card.set_tag("view");
    card.set_id("card");
    card.set_classes({"card"});
    attach(root, card);

    const style::CompiledStyleSheet sheet =
        style::compile_stylesheet("#app { --accent: #102030; --gap: 8px; }\n"
                                  ".card { color: var(--accent); padding: var(--gap); "
                                  "border-top-width: var(--missing, 2px); }\n");

    const style::ComputedStyle root_style = sheet.compute(root, nullptr);
    check_value(root_style, "--accent", "#102030", "custom property computed on the root");

    const style::ComputedStyle card_style = sheet.compute(card, &root_style);
    check_value(card_style, "color", "rgb(16, 32, 48)", "var() resolves through inheritance");
    check_value(card_style, "padding-top", "8px", "var() in an expanded shorthand (top)");
    check_value(card_style, "padding-right", "8px", "var() in an expanded shorthand (right)");
    check_value(card_style, "padding-bottom", "8px", "var() in an expanded shorthand (bottom)");
    check_value(card_style, "padding-left", "8px", "var() in an expanded shorthand (left)");
    check_value(card_style, "border-top-width", "2px", "fallback for a missing token");
}

// Inline declarations win over the cascade and may define or override custom properties themselves;
// the second resolution pass sees both. An unresolvable inline reference behaves like `unset`, so
// an inherited property keeps the parent's computed value.
void test_inline_declarations() {
    ui::Node root(1);
    root.set_element_kind("View");
    root.set_element_id("app");
    ui::Node& card = root.add_child(std::make_unique<ui::Node>(2));
    card.set_element_kind("View");
    card.set_element_id("card");
    card.set_class_name("card");

    const style::CompiledStyleSheet sheet =
        style::compile_stylesheet("#app { color: red; --accent: purple; }\n"
                                  ".card { color: teal; }\n");

    check(card.set_inline_style_text("background-color", "var(--accent)"),
          "inline var over a cascade custom property is accepted");
    check(card.set_inline_style_text("--gap", "6px"), "inline custom property is accepted");
    check(card.set_inline_style_text("padding-left", "var(--gap)"),
          "inline var over an inline custom property is accepted");
    check(card.set_inline_style_text("color", "var(--missing)"),
          "inline unresolved var is accepted");

    style::SceneStyleTree tree(root);
    const style::ComputedStyle root_style = tree.compute(sheet, root);
    const style::ComputedStyle card_style = tree.compute(sheet, card);

    check_value(root_style, "color", "rgb(255, 0, 0)", "root color comes from the cascade");
    check_value(card_style, "background-color", "rgb(128, 0, 128)",
                "inline var sees a cascade custom property");
    check_value(card_style, "padding-left", "6px", "inline var sees an inline custom property");
    check_value(card_style, "color", "rgb(255, 0, 0)",
                "an unresolved inline var falls back to the parent value");
}

// A cycle cannot survive inline application either: both members become invalid and a consumer
// uses its fallback.
void test_inline_cycle() {
    ui::Node root(3);
    root.set_element_kind("View");
    check(root.set_inline_style_text("--a", "var(--b)"), "cycle member a is accepted");
    check(root.set_inline_style_text("--b", "var(--a)"), "cycle member b is accepted");
    check(root.set_inline_style_text("background-color", "var(--a, blue)"),
          "cycle consumer is accepted");

    const style::CompiledStyleSheet sheet = style::compile_stylesheet("");
    style::SceneStyleTree tree(root);
    const style::ComputedStyle computed = tree.compute(sheet, root);
    check(!computed.contains("--a") && !computed.contains("--b"),
          "inline cycle members are invalid");
    check_value(computed, "background-color", "rgb(0, 0, 255)",
                "inline cycle consumer uses the fallback");
}

// The restyle memo (issue #711) computes each node from its parent's memoised cascade style instead
// of re-walking the ancestor chain; it must produce exactly what the walk produces, including for a
// node with inline declarations and for a child of one (the child inherits the parent's computed
// value, inline declarations included: issue #719).
void test_memo_matches_walk() {
    ui::Node root(10);
    root.set_element_kind("View");
    root.set_element_id("app");
    ui::Node& mid = root.add_child(std::make_unique<ui::Node>(11));
    mid.set_element_kind("View");
    mid.set_class_name("card");
    check(mid.set_inline_style_text("color", "blue"),
          "inline color on the middle node is accepted");
    check(mid.set_inline_style_text("--gap", "4px"), "inline custom property is accepted");
    ui::Node& leaf = mid.add_child(std::make_unique<ui::Node>(12));
    leaf.set_element_kind("Text");
    check(leaf.set_inline_style_text("padding-left", "var(--gap)"),
          "inline var on the leaf is accepted");

    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "#app { color: red; --accent: purple; }\n.card { background-color: var(--accent); }\n");

    style::SceneStyleTree walked(root);
    style::SceneStyleTree memoised(root);
    memoised.begin_memo();
    for (const ui::Node* node : {&root, &mid, &leaf}) {
        const style::ComputedStyle expected = walked.compute(sheet, *node);
        const style::ComputedStyle& actual = memoised.resolve(sheet, *node);
        check(actual.properties() == expected.properties(),
              "memoised style equals the walked style");
        check(memoised.compute(sheet, *node).properties() == expected.properties(),
              "compute under a memo equals the walked style");
    }
    // The entries outlive the bracket (the paint pass reads them), and a new generation starts
    // clean.
    const ui::Node* const probe_node = &leaf;
    const style::ComputedStyle* const kept = &memoised.resolve(sheet, *probe_node);
    memoised.end_memo();
    check(&memoised.resolve(sheet, *probe_node) == kept, "a resolved style is kept after end_memo");
    memoised.begin_memo();
    check(memoised.resolve(sheet, *probe_node).properties() ==
              walked.compute(sheet, leaf).properties(),
          "a new generation recomputes the same style");
    memoised.end_memo();

    // The child inherits the inline `color`, and the inline custom property is visible to it.
    const style::ComputedStyle leaf_style = walked.compute(sheet, leaf);
    check_value(leaf_style, "color", "rgb(0, 0, 255)",
                "a child inherits its parent's inline color");
    check_value(leaf_style, "--gap", "4px", "a child inherits its parent's inline custom property");
    check_value(leaf_style, "padding-left", "4px", "inline var sees the parent's inline property");
}

// ADR-113 (issue #1534): a stylesheet rule reads a custom property set inline on the SAME node
// (`style={{ "--w": w }}` plus `.bar { width: var(--w) }`), not only one inherited from an
// ancestor. `var()` resolves inside the cascade, so the node's own inline custom properties must be
// in it; the memoised and the walked paths must agree, and a node without one must not see another
// node's.
void test_stylesheet_reads_own_inline_custom_property() {
    ui::Node root(20);
    root.set_element_kind("View");
    ui::Node& own = root.add_child(std::make_unique<ui::Node>(21));
    own.set_element_kind("Bar");
    ui::Node& plain = root.add_child(std::make_unique<ui::Node>(22));
    plain.set_element_kind("Bar");
    ui::Node& fed = root.add_child(std::make_unique<ui::Node>(23));
    fed.set_element_kind("Bar");
    check(root.set_inline_style_text("--w", "100px"), "an ancestor custom property is accepted");
    check(own.set_inline_style_text("--w", "50px"), "an own custom property is accepted");
    check(own.set_inline_style_text("--c", "red"), "a second own custom property is accepted");
    check(own.set_inline_style_text("--span", "var(--w)"),
          "an own custom property may reference another");

    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "Bar { width: var(--w, 10px); height: var(--span, 7px); color: var(--c, blue); }\n"
        "Bar { padding-left: var(--w, 3px); }\n");

    style::SceneStyleTree walked(root);
    style::SceneStyleTree memoised(root);
    memoised.begin_memo();
    for (style::SceneStyleTree* tree : {&walked, &memoised}) {
        const style::ComputedStyle own_style = tree->compute(sheet, own);
        check_value(own_style, "width", "50px", "a rule reads the node's own custom property");
        check_value(own_style, "padding-left", "50px", "a second rule reads the same value");
        check_value(own_style, "height", "50px", "an own custom property that uses var() resolves");
        check_value(own_style, "color", "rgb(255, 0, 0)",
                    "an own custom property with no ancestor value");
        const style::ComputedStyle plain_style = tree->compute(sheet, plain);
        check_value(plain_style, "width", "100px", "a sibling without one inherits the ancestor's");
        check_value(plain_style, "color", "rgb(0, 0, 255)",
                    "and its own fallback applies where none is set");
    }

    // The value is a state: changing it changes the computed style, and removing it falls back.
    check(own.set_inline_style_text("--w", "80px"), "the value changes");
    style::SceneStyleTree after(root);
    check_value(after.compute(sheet, own), "width", "80px", "the new value reaches the rule");
    own.clear_inline_style();
    check_value(after.compute(sheet, own), "width", "100px",
                "without its own value the node inherits the ancestor's");
    root.clear_inline_style();
    check_value(after.compute(sheet, fed), "width", "10px",
                "with no value anywhere the fallback applies");
}

// A style copy shares its entries; the first write to either side clones them, so the other side
// (and a digest cached with the shared entries) is untouched.
void test_copy_on_write() {
    style::ComputedStyle original;
    original.set("color", "red");
    original.set("width", "10px");
    style::ComputedStyle copy = original;
    check(copy.same_entries(original), "a copy shares the entries");
    original.cache_digest(42);
    check(copy.cached_digest() == 42, "the digest lives with the shared entries");

    copy.set("color", "blue");
    check(!copy.same_entries(original), "a write clones the shared entries");
    check_value(original, "color", "rgb(255, 0, 0)",
                "the original keeps its value after the copy wrote");
    check_value(copy, "color", "rgb(0, 0, 255)", "the copy holds the new value");
    check(original.cached_digest() == 42, "the original keeps its digest");
    check(copy.cached_digest() == 0, "a clone has no cached digest");

    style::ComputedStyle unique;
    unique.set("a", "1");
    unique.cache_digest(7);
    unique.set("a", "2");
    check(unique.cached_digest() == 0, "a write drops the digest of an unshared style");

    style::ComputedStyle shared = original;
    style::ComputedStyle::Entries defaults{{"height", "5px"}, {"width", "99px"}};
    shared.merge_missing(defaults);
    check_value(shared, "height", "5px", "merge_missing adds the missing default");
    check_value(shared, "width", "10px", "merge_missing keeps the existing value");
    check(original.find("height") == nullptr, "merge_missing on a shared style leaves the other");
    check_value(original, "width", "10px", "the other holder keeps every entry");
    check(shared.equals(shared) && !shared.equals(original), "equals compares the entries");
}

// A resolve with many invalid custom properties removes every one of them and keeps the valid
// declarations: the removals are applied as one batch, so all of them must land, not just the
// first. The 64 properties are invalid through one over-deep var() chain (issue #1261).
void test_many_invalid_custom_properties() {
    constexpr int kBad = 64;
    constexpr int kChain = 64; // longer than kMaxVarDepth, so the chain head has no value
    std::string source = "root { --good: blue; color: teal; background-color: var(--good);\n"
                         "border-top-width: var(--missing);\n";
    for (int i = 0; i < kChain; ++i) {
        source += "--p" + std::to_string(i) + ": var(--p" + std::to_string(i + 1) + ");\n";
    }
    source += "--p" + std::to_string(kChain) + ": red;\n";
    for (int i = 0; i < kBad; ++i) {
        source += "--bad" + std::to_string(i) + ": var(--p0);\n";
    }
    source += "}\n";

    const style::CompiledStyleSheet sheet = style::compile_stylesheet(source);
    style::StyleNode root;
    root.set_tag("root");
    const style::ComputedStyle computed = sheet.compute(root, nullptr);

    for (int i = 0; i < kBad; ++i) {
        const std::string name = "--bad" + std::to_string(i);
        check(!computed.contains(name), "an invalid custom property is removed (" + name + ")");
    }
    check_value(computed, "--good", "blue", "a valid custom property survives the batch");
    check_value(computed, "color", "rgb(0, 128, 128)",
                "an ordinary declaration survives the batch");
    check_value(computed, "background-color", "rgb(0, 0, 255)",
                "an ordinary var() still resolves after the batch");
    check(!computed.contains("border-top-width"),
          "an unresolvable ordinary property is removed after the batch");
}

} // namespace

int main() {
    test_cascade_and_inheritance();
    test_inline_declarations();
    test_inline_cycle();
    test_memo_matches_walk();
    test_stylesheet_reads_own_inline_custom_property();
    test_copy_on_write();
    test_many_invalid_custom_properties();
    if (failures != 0) {
        tessera::testing::err() << "style_var: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "style_var: ok\n";
    return 0;
}
