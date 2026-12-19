// SPDX-License-Identifier: MIT

// Typed `@property` computed values (stylesheet-v1 section 10, V1.1): validation against the
// registered syntax, canonical serialization, the registered `initial-value` as the last-resort
// `var()` fallback, and `inherits: false` isolation. A universal (`*`) registration must stay the
// untyped token stream it was before.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <string>
#include <string_view>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "style_property_typed: " << message << "\n";
        ++failures;
    }
}

std::string value_of(const style::ComputedStyle& computed, std::string_view property) {
    const auto value = computed.find(property);
    return value != nullptr ? std::string(*value) : std::string("<absent>");
}

void check_value(const style::ComputedStyle& computed, std::string_view property,
                 std::string_view expected, std::string_view message) {
    const std::string actual = value_of(computed, property);
    if (actual != expected) {
        tessera::testing::err() << "style_property_typed: " << message << " (" << property << " = "
                                << actual << ", expected " << expected << ")\n";
        ++failures;
    }
}

void attach(style::StyleNode& parent, style::StyleNode& child) {
    child.parent = &parent;
    parent.children().push_back(&child);
}

// A typed `<length>` value is canonically serialized (`10PX` -> `10px`), and a value that does not
// match the syntax is the guaranteed-invalid value: the property is dropped, and a `var()` that
// reads it falls back to the inline fallback if one exists, else to the registered initial value.
void test_typed_length_validation_and_canonical_form() {
    style::StyleNode root;
    root.set_tag("root");
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "@property --len { syntax: '<length>'; inherits: true; initial-value: 0px; }\n"
        "root { --len: 10PX; width: var(--len); }\n");
    const style::ComputedStyle good = sheet.compute(root, nullptr);
    check_value(good, "--len", "10px", "a length is canonicalized (unit case)");
    check_value(good, "width", "10px", "a typed custom property resolves through var()");

    const style::CompiledStyleSheet bad = style::compile_stylesheet(
        "@property --len { syntax: '<length>'; inherits: true; initial-value: 0px; }\n"
        "root { --len: red; width: var(--len); height: var(--len, 5px); }\n");
    const style::ComputedStyle computed = bad.compute(root, nullptr);
    check(!computed.contains("--len"), "a mismatched value is the guaranteed-invalid value");
    check_value(computed, "width", "0px", "without an inline fallback the initial value applies");
    check_value(computed, "height", "5px", "an inline fallback wins over the initial value");
}

// The registered initial value is the fallback for a `var()` reference to a property that was
// never set (and it is the canonical form, not the raw descriptor text).
void test_registered_initial_value_fallback() {
    style::StyleNode root;
    root.set_tag("root");
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "@property --len { syntax: '<length>'; inherits: true; initial-value: 5PX; }\n"
        "root { width: var(--len); }\n");
    const style::ComputedStyle computed = sheet.compute(root, nullptr);
    check(!computed.contains("--len"), "an unset registered property is not materialized");
    check_value(computed, "width", "5px", "the registered initial value is the var() fallback");
}

// `inherits: false` overrides the custom-property inheritance default: a child that does not set
// the property computes the initial value, not the parent's value.
void test_inherits_false_isolation() {
    style::StyleNode root;
    root.set_tag("root");
    root.set_id("app");
    style::StyleNode child;
    child.set_tag("view");
    child.set_classes({"card"});
    attach(root, child);

    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "@property --len { syntax: '<length>'; inherits: false; initial-value: 8px; }\n"
        "#app { --len: 10px; width: var(--len); }\n"
        ".card { height: var(--len); }\n");

    const style::ComputedStyle root_style = sheet.compute(root, nullptr);
    const style::ComputedStyle child_style = sheet.compute(child, &root_style);
    check_value(root_style, "--len", "10px", "the declaring element keeps its value");
    check_value(root_style, "width", "10px", "the declaring element resolves through var()");
    check(!child_style.contains("--len"), "the child does not inherit a non-inheriting property");
    check_value(child_style, "height", "8px", "the child computes the registered initial value");
}

// An explicit `inherit` still works for an `inherits: false` registration: the keyword is the
// author's opt-in, not the default.
void test_inherits_false_explicit_inherit() {
    style::StyleNode root;
    root.set_tag("root");
    root.set_id("app");
    style::StyleNode child;
    child.set_tag("view");
    child.set_classes({"card"});
    attach(root, child);

    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "@property --len { syntax: '<length>'; inherits: false; initial-value: 8px; }\n"
        "#app { --len: 10px; }\n"
        ".card { --len: inherit; height: var(--len); }\n");
    const style::ComputedStyle root_style = sheet.compute(root, nullptr);
    const style::ComputedStyle child_style = sheet.compute(child, &root_style);
    check_value(child_style, "--len", "10px", "an explicit inherit opts back into inheritance");
    check_value(child_style, "height", "10px", "the inherited value reaches var()");
}

// `inherits: true` keeps the normal custom-property inheritance, unchanged by registration.
void test_inherits_true_pass_through() {
    style::StyleNode root;
    root.set_tag("root");
    root.set_id("app");
    style::StyleNode child;
    child.set_tag("view");
    child.set_classes({"card"});
    attach(root, child);

    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "@property --len { syntax: '<length>'; inherits: true; initial-value: 1px; }\n"
        "#app { --len: 12px; }\n"
        ".card { height: var(--len); }\n");
    const style::ComputedStyle root_style = sheet.compute(root, nullptr);
    const style::ComputedStyle child_style = sheet.compute(child, &root_style);
    check_value(child_style, "--len", "12px", "an inheriting registration passes through");
    check_value(child_style, "height", "12px", "the inherited typed value reaches var()");
}

// A universal (`*`) registration promises no typing for the custom property itself: its token
// stream is neither validated nor rewritten; a consumer property still canonicalizes the value it
// receives through var() (a typed `width` serializes `10PX` as `10px`).
void test_universal_stays_untyped() {
    style::StyleNode root;
    root.set_tag("root");
    style::StyleNode child;
    child.set_tag("view");
    attach(root, child);

    const style::CompiledStyleSheet sheet =
        style::compile_stylesheet("@property --any { syntax: '*'; inherits: true; }\n"
                                  "root { --any:  10PX  ; width: var(--any, 3px); }\n"
                                  "view { height: var(--any, 7px); }\n");
    const style::ComputedStyle root_style = sheet.compute(root, nullptr);
    const style::ComputedStyle child_style = sheet.compute(child, &root_style);
    check_value(root_style, "--any", "10PX",
                "a universal registration keeps the token stream (only outer trim)");
    check_value(root_style, "width", "10px", "a universal value still types the consumer property");
    check_value(child_style, "height", "10px", "a universal registration keeps inheritance");
}

// Alternation picks the component that matches; color and number values are normalized.
void test_alternation_and_other_types() {
    style::StyleNode root;
    root.set_tag("root");

    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "@property --v { syntax: '<length> | <number>'; inherits: true; initial-value: 1; }\n"
        "root { --v: 2.50; }\n");
    check_value(sheet.compute(root, nullptr), "--v", "2.5", "<number> is normalized");

    const style::CompiledStyleSheet length_sheet = style::compile_stylesheet(
        "@property --v { syntax: '<length> | <number>'; inherits: true; initial-value: 1; }\n"
        "root { --v: 10PX; }\n");
    check_value(length_sheet.compute(root, nullptr), "--v", "10px",
                "the <length> arm canonicalizes its unit");

    const style::CompiledStyleSheet color_sheet = style::compile_stylesheet(
        "@property --c { syntax: '<color>'; inherits: true; initial-value: #000; }\n"
        "root { --c: #102030; }\n");
    check_value(color_sheet.compute(root, nullptr), "--c", "rgb(16, 32, 48)",
                "<color> is re-emitted as a canonical rgb()");

    const style::CompiledStyleSheet integer_sheet = style::compile_stylesheet(
        "@property --n { syntax: '<integer>'; inherits: true; initial-value: 0; }\n"
        "root { --n: 3.0; }\n");
    check_value(integer_sheet.compute(root, nullptr), "--n", "3", "<integer> drops the fraction");

    const style::CompiledStyleSheet keyword_sheet = style::compile_stylesheet(
        "@property --mode { syntax: 'light | dark'; inherits: true; initial-value: dark; }\n"
        "root { --mode: light; }\n");
    check_value(keyword_sheet.compute(root, nullptr), "--mode", "light",
                "a keyword syntax keeps the matched keyword");

    const style::CompiledStyleSheet bad_keyword_sheet = style::compile_stylesheet(
        "@property --mode { syntax: 'light | dark'; inherits: true; initial-value: dark; }\n"
        "root { --mode: DARK; background-color: var(--mode); }\n");
    check_value(bad_keyword_sheet.compute(root, nullptr), "background-color", "dark",
                "a keyword mismatch falls back to the initial value");
}

// The `+` and `#` multipliers validate every item and join canonically.
void test_multiplier_syntax() {
    style::StyleNode root;
    root.set_tag("root");

    const style::CompiledStyleSheet space_sheet = style::compile_stylesheet(
        "@property --sizes { syntax: '<length>+'; inherits: true; initial-value: 1px; }\n"
        "root { --sizes: 10PX   2EM; }\n");
    check_value(space_sheet.compute(root, nullptr), "--sizes", "10px 2em",
                "a + list canonicalizes each item and joins with one space");

    const style::CompiledStyleSheet comma_sheet = style::compile_stylesheet(
        "@property --tints { syntax: '<color>#'; inherits: true; initial-value: red; }\n"
        "root { --tints: #102030,red; }\n");
    check_value(comma_sheet.compute(root, nullptr), "--tints", "rgb(16, 32, 48), rgb(255, 0, 0)",
                "a # list canonicalizes each item and joins with a comma");

    const style::CompiledStyleSheet bad_sheet = style::compile_stylesheet(
        "@property --sizes { syntax: '<length>+'; inherits: true; initial-value: 1px; }\n"
        "root { --sizes: 1px red; width: var(--sizes); }\n");
    const style::ComputedStyle computed = bad_sheet.compute(root, nullptr);
    check(!computed.contains("--sizes"), "one bad item invalidates the whole + list");
    check_value(computed, "width", "1px", "the initial value stands in for the bad list");
}

} // namespace

int main() {
    test_typed_length_validation_and_canonical_form();
    test_registered_initial_value_fallback();
    test_inherits_false_isolation();
    test_inherits_false_explicit_inherit();
    test_inherits_true_pass_through();
    test_universal_stays_untyped();
    test_alternation_and_other_types();
    test_multiplier_syntax();
    if (failures != 0) {
        tessera::testing::err() << "style_property_typed: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "style_property_typed: ok\n";
    return 0;
}
