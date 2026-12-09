// SPDX-License-Identifier: MIT
//
// `tessera sx-classify` (ADR-113, issue #1534). The assertions are the classification contract: a
// literal becomes a declaration, a palette or theme callback becomes a token read, a state/prop
// expression becomes a custom property consumed by `var()`, and nothing it cannot map is dropped
// silently.

#include "sx_classify.hpp"
#include "sx_names.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

using tessera::port_check::classify_sx;
using tessera::port_check::render_sx_text;
using tessera::port_check::SxResult;

int failures = 0;

void check(bool condition, std::string_view name) {
    if (!condition) {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    }
}

bool has(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

void test_static_and_palette() {
    const SxResult r =
        classify_sx("{ p: 2, bgcolor: 'primary.main', width: 0.5, opacity: 0.8, display: 'flex' }");
    check(r.error.empty(), "static: parses");
    check(has(r.stylesheet, ".sx {"), "static: the class rule");
    check(has(r.stylesheet, "padding: 16px;"), "static: spacing is multiplied by 8px");
    check(has(r.stylesheet, "background-color: var(--accent);"),
          "static: a palette string reads a theme token");
    check(has(r.stylesheet, "width: 50%;"), "static: a fraction width is a percentage");
    check(has(r.stylesheet, "opacity: 0.8;"), "static: opacity stays unitless");
    check(has(r.stylesheet, "display: flex;"), "static: a string stays as written");
    check(r.theme_tokens.size() == 1 && r.theme_tokens[0] == "--accent",
          "static: the token is listed");
    check(r.static_count == 4 && r.theme_count == 1 && r.dynamic_count == 0, "static: counts");
    check(r.style_attribute.empty(), "static: no style attribute");
    check(r.manual.empty(), "static: nothing manual");
}

void test_dynamic_values() {
    const SxResult r = classify_sx("{ width, color: isActive ? 'red' : 'blue', mt: 1 }");
    check(r.error.empty(), "dynamic: parses");
    check(has(r.stylesheet, "width: var(--sx-width);"), "dynamic: the rule consumes var()");
    check(has(r.stylesheet, "color: var(--sx-color);"), "dynamic: a ternary is a custom property");
    check(has(r.stylesheet, "margin-top: 8px;"), "dynamic: a static entry beside it");
    check(r.style_attribute ==
              "style={{ \"--sx-width\": width, \"--sx-color\": isActive ? 'red' : 'blue' }}",
          "dynamic: the style attribute carries the expressions");
    check(r.dynamic_count == 2, "dynamic: counts");
    check(r.manual.size() == 1 && r.manual[0].key == "width",
          "dynamic: a dynamic sizing value is flagged for review");
}

void test_nested_and_responsive() {
    const SxResult r = classify_sx(
        "{ '&:hover': { bgcolor: 'primary.dark' }, px: { xs: 1, md: 3 }, '& .label': { m: 0 } }");
    check(r.error.empty(), "nested: parses");
    check(has(r.stylesheet, ".sx:hover {"), "nested: &:hover keeps the class");
    check(has(r.stylesheet, "background-color: var(--accent-pressed);"), "nested: token");
    check(has(r.stylesheet, ".sx .label {"), "nested: a descendant selector");
    check(has(r.stylesheet, "padding-left: 8px;"), "responsive: xs is the base rule");
    check(has(r.stylesheet, "@media (min-width: 900px) {"), "responsive: md is a media rule");
    check(has(r.stylesheet, "padding-right: 24px;"), "responsive: both sides of px");
    check(r.responsive_count == 1, "responsive: counted once per key");
}

void test_theme_callback() {
    const SxResult r =
        classify_sx("(theme) => ({ color: theme.palette.text.secondary, p: theme.spacing(3), "
                    "borderRadius: theme.shape.borderRadius, "
                    "bgcolor: alpha(theme.palette.primary.main, 0.1) })");
    check(r.error.empty(), "theme: parses");
    check(has(r.stylesheet, "color: var(--on-surface-muted);"), "theme: palette member");
    check(has(r.stylesheet, "padding: 24px;"), "theme: spacing call");
    check(has(r.stylesheet, "border-radius: var(--radius-md);"), "theme: shape");
    check(
        has(r.stylesheet, "background-color: color-mix(in srgb, var(--accent) 10%, transparent);"),
        "theme: alpha becomes color-mix");
    check(r.theme_tokens.size() == 3 && r.theme_tokens[0] == "--accent" &&
              r.theme_tokens[1] == "--on-surface-muted" && r.theme_tokens[2] == "--radius-md",
          "theme: tokens sorted and unique");
}

// ADR-113 owner decision resolved: a palette path the bundled themes define maps to their own token
// (ADR-064 naming); one they do not define keeps the mechanical name for the project theme.
void test_builtin_and_project_tokens() {
    using tessera::port_check::is_builtin_token;
    using tessera::port_check::palette_token;
    check(palette_token("error.main") == "--danger" &&
              palette_token("background.paper") == "--surface-raised" &&
              palette_token("divider") == "--border",
          "tokens: built-in mapping");
    check(palette_token("grey.100") == "--color-grey-100" && !is_builtin_token("--color-grey-100"),
          "tokens: an undefined group keeps the mechanical name");
    check(is_builtin_token("--accent") && is_builtin_token("--radius-md"), "tokens: built-in set");
    const SxResult r = classify_sx("{ bgcolor: 'grey.100' }");
    check(render_sx_text(r).find("(define in the project theme)") != std::string::npos,
          "tokens: the report says which to define");
}

void test_manual_and_errors() {
    const SxResult r = classify_sx("{ ...extra, [key]: 1, color: (t) => t.custom.x }");
    check(r.error.empty(), "manual: parses");
    check(r.manual.size() == 3, "manual: spread, computed key and unknown callback are reported");
    check(has(r.stylesheet, "sx-classify: manual"), "manual: reported in the stylesheet too");
    check(!classify_sx("not an object").error.empty(), "error: a non-object is rejected");
    check(!classify_sx("{ a: { b: ").error.empty(), "error: an unterminated object is rejected");
}

void test_names_and_media_keys() {
    const SxResult r = classify_sx("{ width: a, '&:hover': { width: b }, "
                                   "'@media (min-width:600px)': { p: 4 } }");
    check(r.style_attribute == "style={{ \"--sx-width\": a, \"--sx-width-hover\": b }}",
          "names: a nested selector gets its own custom property");
    check(has(r.stylesheet, "@media (min-width:600px) {"), "media: an @media key is kept");
    check(has(r.stylesheet, "padding: 32px;"), "media: its entries are classified");
    const SxResult named = classify_sx("{ m: 1 }", {.class_name = "card"});
    check(has(named.stylesheet, ".card {"), "options: the class name");
}

} // namespace

int main() {
    test_static_and_palette();
    test_dynamic_values();
    test_nested_and_responsive();
    test_theme_callback();
    test_builtin_and_project_tokens();
    test_manual_and_errors();
    test_names_and_media_keys();
    if (failures != 0) {
        std::cerr << failures << " sx_classify checks failed\n";
        return 1;
    }
    std::cout << "sx_classify tests passed\n";
    return 0;
}
