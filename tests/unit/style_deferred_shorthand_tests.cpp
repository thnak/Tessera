// SPDX-License-Identifier: MIT

// `var()` inside the background, border and outline shorthands (issue #1880): the expansion waits
// for computed-value time, then the substituted text goes through the ordinary longhand path, so
// the computed longhands equal the same value written as longhands.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "style_deferred_shorthand: " << message << "\n";
        ++failures;
    }
}

struct Node {
    style::StyleNode node;
    explicit Node(std::string_view id) {
        node.set_tag("view");
        node.set_id(std::string(id));
    }
};

std::string value_of(const style::ComputedStyle& computed, std::string_view property) {
    const auto value = computed.find(property);
    return value == nullptr ? std::string("<absent>") : std::string(*value);
}

const std::vector<std::string_view> kBorder = {
    "border-top-width", "border-right-width", "border-bottom-width", "border-left-width",
    "border-top-style", "border-right-style", "border-bottom-style", "border-left-style",
    "border-top-color", "border-right-color", "border-bottom-color", "border-left-color"};
const std::vector<std::string_view> kOutline = {"outline-width", "outline-style", "outline-color"};
const std::vector<std::string_view> kBackground = {"background-color", "background-image"};

struct Computed {
    style::CompiledStyleSheet sheet;
    Node target{"t"};
    style::ComputedStyle style;
    std::vector<style::StyleDiagnostic> diagnostics;

    explicit Computed(std::string_view css)
        : sheet(style::compile_stylesheet(std::string(css))) {
        diagnostics = {};
        style = style::compute_style(nullptr, sheet.cascade(target.node), &diagnostics, nullptr,
                                     &sheet.property_registrations());
    }
};

// The computed longhands of `shorthand_css` equal those of `longhand_css`.
void same(std::string_view name, std::string_view shorthand_css, std::string_view longhand_css,
          const std::vector<std::string_view>& properties) {
    const Computed a(shorthand_css);
    const Computed b(longhand_css);
    check(a.sheet.diagnostics().empty(), std::string(name) + ": no preparation diagnostic");
    check(a.diagnostics.empty(), std::string(name) + ": no resolution diagnostic");
    for (const std::string_view property : properties) {
        const std::string left = value_of(a.style, property);
        const std::string right = value_of(b.style, property);
        check(left == right, std::string(name) + ": " + std::string(property) + " is '" + left +
                                 "', longhands give '" + right + "'");
    }
}

void test_issue_snippets() {
    same("gradient background",
         "#t { --a: #102030; --b: #405060; background: linear-gradient(180deg, var(--a), "
         "var(--b)); }",
         "#t { background-color: transparent; "
         "background-image: linear-gradient(180deg, #102030, #405060); }",
         kBackground);
    same("background colour", "#t { --c: #336699; background: var(--c); }",
         "#t { background-color: #336699; background-image: none; }", kBackground);
    same("border", "#t { --w: 3px; --c: #ff0000; border: var(--w) solid var(--c); }",
         "#t { border-width: 3px; border-style: solid; border-color: #ff0000; }", kBorder);
    same("outline fallback", "#t { outline: 2px solid var(--ring, #000); }",
         "#t { outline-width: 2px; outline-style: solid; outline-color: #000; }", kOutline);
    same("outline token", "#t { --ring: #0a0b0c; outline: 2px solid var(--ring, #000); }",
         "#t { outline-width: 2px; outline-style: solid; outline-color: #0a0b0c; }", kOutline);
    same("border side", "#t { --w: 2px; --c: #123456; border-top: var(--w) dashed var(--c); }",
         "#t { border-top-width: 2px; border-top-style: dashed; border-top-color: #123456; }",
         {"border-top-width", "border-top-style", "border-top-color", "border-right-width"});
    same("whole value", "#t { --b: 2px dashed #00ff00; border: var(--b); }",
         "#t { border-width: 2px; border-style: dashed; border-color: #00ff00; }", kBorder);
    same("layers", "#t { --c: #101010; background: linear-gradient(#000000, #ffffff), var(--c); }",
         "#t { background-color: #101010; "
         "background-image: linear-gradient(#000000, #ffffff), none; }",
         {"background-color"});
    same("env fallback", "#t { outline: 1px solid env(missing-name, #abcdef); }",
         "#t { outline-width: 1px; outline-style: solid; outline-color: #abcdef; }", kOutline);
}

void test_inheritance() {
    style::StyleNode root;
    root.set_tag("view");
    root.set_id("root");
    style::StyleNode child;
    child.set_tag("view");
    child.set_id("child");
    child.parent = &root;
    root.children().push_back(&child);
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "#root { --w: 4px; --c: #aa0000; } #child { border: var(--w) solid var(--c); }");
    const style::ComputedStyle parent = sheet.compute(root, nullptr);
    const style::ComputedStyle computed = sheet.compute(child, &parent);
    check(value_of(computed, "border-left-width") == "4px", "inherited token reaches the border");
    check(value_of(computed, "border-left-color") == "rgb(170, 0, 0)", "inherited colour token");
    check(value_of(computed, "border-left-style") == "solid", "literal component stays");
}

void test_invalid_at_computed_value_time() {
    const Computed missing("#t { border: var(--w) solid var(--nope); }");
    const Computed plain("#t { }");
    for (const std::string_view property : kBorder) {
        check(value_of(missing.style, property) == value_of(plain.style, property),
              std::string("an unresolved reference is unset: ") + std::string(property));
    }
    check(missing.diagnostics.size() == 1, "one diagnostic for the whole shorthand");
    check(!missing.diagnostics.empty() && missing.diagnostics.front().property == "border",
          "the diagnostic names the shorthand");

    const Computed cycle("#t { --a: var(--b); --b: var(--a); outline: 2px solid var(--a); }");
    const Computed none("#t { }");
    check(value_of(cycle.style, "outline-style") == value_of(none.style, "outline-style"),
          "a cycle leaves the shorthand unset");

    const Computed bad("#t { --x: banana; background: var(--x); }");
    check(value_of(bad.style, "background-image") == value_of(none.style, "background-image"),
          "a substituted value that is not a background is dropped");
    check(!bad.diagnostics.empty(), "an invalid substituted value is reported");
}

void test_cascade_order_and_important() {
    // A later longhand wins over the earlier deferred shorthand, an earlier one loses to it.
    const Computed later("#t { --w: 3px; --c: #ff0000; border: var(--w) solid var(--c); "
                         "border-top-color: #00ff00; }");
    check(value_of(later.style, "border-top-color") == "rgb(0, 255, 0)", "later longhand wins");
    check(value_of(later.style, "border-left-color") == "rgb(255, 0, 0)",
          "the rest keeps the shorthand");
    const Computed earlier("#t { --w: 3px; --c: #ff0000; border-top-color: #00ff00; border: "
                           "var(--w) solid var(--c); }");
    check(value_of(earlier.style, "border-top-color") == "rgb(255, 0, 0)", "later shorthand wins");

    const Computed important("#t { --w: 3px; --c: #ff0000; "
                             "border: var(--w) solid var(--c) !important; "
                             "border-top-color: #00ff00; }");
    check(value_of(important.style, "border-top-color") == "rgb(255, 0, 0)", "!important survives");
    const Computed lost("#t { --c: #ff0000; outline: 2px solid var(--c); } "
                        "#t { outline-color: #0000ff !important; }");
    check(value_of(lost.style, "outline-color") == "rgb(0, 0, 255)", "an important longhand wins");
}

// `border: 1px solid var(--c)` classifies, so it keeps the per-longhand `var(--token)` form.
void test_fast_path_kept() {
    const style::PropertyRegistry registry;
    const auto fast = registry.expand(style::Declaration{"border", "1px solid var(--c)", false, 0});
    check(fast.diagnostics.empty() && fast.declarations.size() == 12, "fast path expands");
    bool colour_is_var = false;
    for (const style::Declaration& declaration : fast.declarations) {
        if (declaration.property == "border-top-color") {
            colour_is_var = declaration.value == "var(--c)";
        }
    }
    check(colour_is_var, "the colour longhand holds the bare reference");
    const auto plain = registry.expand(style::Declaration{"border", "1px solid red", false, 0});
    check(plain.declarations.size() == 12 && plain.declarations.front().value == "1px",
          "a value without var() is untouched");
    const auto deferred =
        registry.expand(style::Declaration{"border", "var(--w) solid var(--c)", false, 0});
    check(deferred.diagnostics.empty() && deferred.declarations.size() == 12,
          "an ambiguous reference defers instead of reporting");
}

} // namespace

int main() {
    test_issue_snippets();
    test_inheritance();
    test_invalid_at_computed_value_time();
    test_cascade_order_and_important();
    test_fast_path_kept();
    if (failures != 0) {
        tessera::testing::err() << "style_deferred_shorthand: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "style_deferred_shorthand: ok\n";
    return 0;
}
