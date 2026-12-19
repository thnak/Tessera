// SPDX-License-Identifier: MIT

// The custom properties of a computed style are one block shared with every descendant that
// declares none of its own: a theme puts a hundred tokens on the root, and copying them into every
// node's style was the dominant cost of a cold style pass and of every inline-styled row. These pin
// that sharing and everything that must not change with it: lookup, enumeration order, copy on
// write, equality, interning and `var()` resolution.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/style_interner.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace style = tessera::ui::style;
using style::ComputedStyle;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "style_custom_block: " << message << "\n";
        ++failures;
    }
}

bool is(const ComputedStyle& computed, std::string_view property, std::string_view expected) {
    const auto value = computed.find(property);
    return value != nullptr && *value == expected;
}

ComputedStyle theme_root() {
    ComputedStyle root;
    root.set("--accent", "#0b5cad");
    root.set("--space-4", "16px");
    root.set("--gap", "var(--space-4)");
    root.set("color", "black");
    return root;
}

style::CascadeDeclaration decl(std::string property, std::string value) {
    return style::CascadeDeclaration{
        std::move(property),   std::move(value), false, style::Origin::Author, {}, 1,
        style::kUnlayeredLayer};
}

void test_a_child_shares_the_parents_block() {
    ComputedStyle root = theme_root();
    ComputedStyle child;
    child.adopt_custom_properties(root);
    check(child.shares_custom_properties(root), "the child holds the parent's block");
    check(child.custom_delta().size() == 3, "all three tokens are visible through the child");
    check(is(child, "--accent", "#0b5cad"), "a token reads through the shared block");
    check(child.contains("--space-4"), "contains sees a custom property the style carries");
    check(child.delta().empty(), "no ordinary entry was copied");
}

void test_a_write_clones_the_block_and_leaves_the_parent() {
    ComputedStyle root = theme_root();
    ComputedStyle child;
    child.adopt_custom_properties(root);
    child.set("--accent", "red");
    child.set("--extra", "1");
    check(!child.shares_custom_properties(root), "a write gave the child its own block");
    check(is(child, "--accent", "red") && is(child, "--extra", "1"), "the child sees its values");
    check(is(root, "--accent", "#0b5cad") && root.find("--extra") == nullptr,
          "the parent's block is untouched");

    ComputedStyle other;
    other.adopt_custom_properties(root);
    child.erase("--space-4");
    check(child.find("--space-4") == nullptr && is(other, "--space-4", "16px"),
          "erasing on a clone does not erase for a sibling");
}

void test_writing_the_same_value_keeps_the_sharing() {
    ComputedStyle root = theme_root();
    ComputedStyle child;
    child.adopt_custom_properties(root);
    child.set("--accent", "#0b5cad");
    check(child.shares_custom_properties(root), "an identical write does not clone the block");
    child.erase("--not-there");
    check(child.shares_custom_properties(root), "erasing an absent name does not clone either");
}

void test_properties_enumerates_custom_names_first_in_name_order() {
    ComputedStyle root = theme_root();
    root.set("width", "10px");
    std::vector<std::string> names;
    for (const auto& [name, value] : root.properties()) {
        (void)value;
        names.emplace_back(name);
    }
    check(names.size() == 5, "every entry is enumerated once");
    bool sorted = true;
    for (std::size_t i = 1; i < names.size(); ++i) {
        sorted = sorted && names[i - 1] < names[i];
    }
    check(sorted, "enumeration stays in byte order of the names");
    check(names.front() == "--accent" && names.back() == "width", "custom names come first");
}

void test_equality_sees_the_block() {
    ComputedStyle root = theme_root();
    ComputedStyle a;
    a.adopt_custom_properties(root);
    ComputedStyle b;
    b.adopt_custom_properties(root);
    check(a.equals(b), "two styles over one block are equal");
    b.set("--accent", "red");
    check(!a.equals(b), "a different custom value makes them differ");
    a.set("--accent", "red");
    check(a.equals(b) && !a.shares_custom_properties(b),
          "equal contents in separate blocks are still equal");
}

void test_compute_style_shares_and_resolves() {
    // The root declares tokens; a child that declares none shares the block, and a child property
    // that uses a token resolves against it.
    style::CascadeTable root_table;
    root_table.add(decl("--accent", "#0b5cad"));
    root_table.add(decl("--pad", "var(--accent)"));
    const ComputedStyle root = style::compute_style(nullptr, root_table);
    check(is(root, "--pad", "#0b5cad"), "the root resolves its own var()");
    check(root.custom_properties_resolved(), "the root block is marked resolved");

    style::CascadeTable child_table;
    child_table.add(decl("color", "var(--accent)"));
    const ComputedStyle child = style::compute_style(&root, child_table);
    check(child.shares_custom_properties(root), "a child with no custom declaration shares");
    check(is(child, "color", "rgb(11, 92, 173)"), "a token from the shared block substitutes");

    style::CascadeTable own_table;
    own_table.add(decl("--accent", "red"));
    own_table.add(decl("color", "var(--accent)"));
    const ComputedStyle own = style::compute_style(&root, own_table);
    check(!own.shares_custom_properties(root) && is(own, "color", "rgb(255, 0, 0)"),
          "a node that overrides a token gets its own block and uses it");
    check(is(own, "--pad", "#0b5cad"), "the inherited sibling token is still there");
}

void test_an_unresolved_parent_block_is_resolved_by_the_child() {
    // A parent built by hand never went through resolve_variables: its block holds a raw var().
    ComputedStyle parent = theme_root();
    check(!parent.custom_properties_resolved(), "a hand-built block is not marked resolved");
    const ComputedStyle child = style::compute_style(&parent, style::CascadeTable{});
    check(is(child, "--gap", "16px"),
          "the child resolves the inherited var() instead of copying it");
    check(is(parent, "--gap", "var(--space-4)"), "the parent is left as it was");
}

void test_the_interner_folds_equal_blocks() {
    ComputedStyle root = theme_root();
    ComputedStyle a;
    a.adopt_custom_properties(root);
    a.set("--x", "1");
    ComputedStyle b;
    b.adopt_custom_properties(root);
    b.set("--x", "1");
    style::StyleInterner interner;
    const ComputedStyle first = interner.intern(a);
    const ComputedStyle second = interner.intern(b);
    check(first.same_entries(second), "two clones with the same override intern to one style");
    ComputedStyle c;
    c.adopt_custom_properties(root);
    c.set("--x", "2");
    check(!interner.intern(c).same_entries(first), "a different override does not");
}

void test_merge_missing_keeps_the_block() {
    ComputedStyle root = theme_root();
    ComputedStyle child;
    child.adopt_custom_properties(root);
    ComputedStyle::Entries defaults{{"height", "5px"}};
    child.merge_missing(defaults);
    check(child.shares_custom_properties(root) && is(child, "height", "5px"),
          "merging defaults keeps the shared block");
}

} // namespace

int main() {
    test_a_child_shares_the_parents_block();
    test_a_write_clones_the_block_and_leaves_the_parent();
    test_writing_the_same_value_keeps_the_sharing();
    test_properties_enumerates_custom_names_first_in_name_order();
    test_equality_sees_the_block();
    test_compute_style_shares_and_resolves();
    test_an_unresolved_parent_block_is_resolved_by_the_child();
    test_the_interner_folds_equal_blocks();
    test_merge_missing_keeps_the_block();
    return failures == 0 ? 0 : 1;
}
