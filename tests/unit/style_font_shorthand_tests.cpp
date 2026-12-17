// SPDX-License-Identifier: MIT

// The `font` shorthand (issue #1883): expansion to the five longhands, rejection of the forms V1
// does not model inside it, and `var()` through the deferred-shorthand path (issue #1880).

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/cascade.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/property_registry.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "style_font_shorthand: " << message << "\n";
        ++failures;
    }
}

std::string find_value(const style::PropertyExpansionResult& result, std::string_view property) {
    for (const style::Declaration& declaration : result.declarations) {
        if (declaration.property == property) {
            return declaration.value;
        }
    }
    return "<absent>";
}

style::PropertyExpansionResult expand(std::string_view value, bool important = false) {
    const style::PropertyRegistry registry;
    return registry.expand(style::Declaration{"font", std::string(value), important, 5});
}

void expect_font(std::string_view css, std::string_view style_value, std::string_view weight,
                 std::string_view size, std::string_view line_height, std::string_view family) {
    const auto result = expand(css);
    const std::string name(css);
    check(result.diagnostics.empty(), name + ": clean");
    check(result.declarations.size() == 5, name + ": five longhands");
    check(find_value(result, "font-style") == style_value, name + ": style " +
                                                              find_value(result, "font-style"));
    check(find_value(result, "font-weight") == weight, name + ": weight " +
                                                           find_value(result, "font-weight"));
    check(find_value(result, "font-size") == size, name + ": size " +
                                                       find_value(result, "font-size"));
    check(find_value(result, "line-height") == line_height,
          name + ": line-height " + find_value(result, "line-height"));
    check(find_value(result, "font-family") == family, name + ": family " +
                                                           find_value(result, "font-family"));
}

void test_expansion() {
    expect_font("14px sans-serif", "normal", "400", "14px", "normal", "sans-serif");
    expect_font("600 13px/1.5 \"Inter\", system-ui, sans-serif", "normal", "600", "13px", "1.5",
                "\"Inter\", system-ui, sans-serif");
    expect_font("italic bold 1.25rem / 28px Georgia, serif", "italic", "bold", "1.25rem", "28px",
                "Georgia, serif");
    expect_font("normal normal 12px mono", "normal", "400", "12px", "normal", "mono");
    expect_font("oblique 300 large serif", "oblique", "300", "large", "normal", "serif");
    expect_font("11px/calc(1px + 1em) 'My Font'", "normal", "400", "11px", "calc(1px + 1em)",
                "'My Font'");
    expect_font("bold calc(1rem + 2px) serif", "normal", "bold", "calc(1rem + 2px)", "normal",
                "serif");

    const auto result = expand("12px serif", true);
    check(result.declarations.size() == 5 && result.declarations[0].important &&
              result.declarations[0].offset == 5,
          "important and offset carried to the longhands");
    for (const auto& longhand : {"font-style", "font-weight", "font-size", "line-height",
                                 "font-family"}) {
        check(find_value(expand("inherit"), longhand) == "inherit",
              std::string("font: inherit reaches ") + longhand);
    }
}

void test_rejections() {
    for (const std::string_view system : {"caption", "icon", "menu", "message-box",
                                          "small-caption", "status-bar"}) {
        const auto result = expand(system);
        check(result.declarations.empty() && result.diagnostics.size() == 1 &&
                  result.diagnostics[0].kind == style::StyleDiagnosticKind::UnsupportedValue,
              std::string("system font ") + std::string(system) + " is diagnosed");
    }
    for (const std::string_view css : {"small-caps 12px serif", "condensed 12px serif",
                                       "italic ultra-expanded 12px serif"}) {
        const auto result = expand(css);
        check(result.declarations.empty() && result.diagnostics.size() == 1 &&
                  result.diagnostics[0].kind == style::StyleDiagnosticKind::UnsupportedValue &&
                  result.diagnostics[0].property == "font",
              std::string(css) + ": variant/stretch is diagnosed, not guessed");
    }
    for (const std::string_view css : {"", "12px", "serif", "12px /", "12px/1.5", "italic italic 1px a",
                                       "bold 700 12px serif", "bogus 12px serif"}) {
        const auto result = expand(css);
        check(result.declarations.empty() && result.diagnostics.size() == 1 &&
                  result.diagnostics[0].kind == style::StyleDiagnosticKind::InvalidShorthand,
              std::string("invalid font '") + std::string(css) + "' is one InvalidShorthand");
    }
}

struct Computed {
    style::CompiledStyleSheet sheet;
    style::StyleNode node;
    style::ComputedStyle computed;
    std::vector<style::StyleDiagnostic> diagnostics;

    explicit Computed(std::string_view css) : sheet(style::compile_stylesheet(std::string(css))) {
        node.set_tag("view");
        node.set_id("t");
        computed = style::compute_style(nullptr, sheet.cascade(node), &diagnostics, nullptr,
                                        &sheet.property_registrations());
    }
    std::string value(std::string_view property) const {
        const auto found = computed.find(property);
        return found == nullptr ? std::string("<absent>") : std::string(*found);
    }
};

void test_cascade_and_var() {
    const Computed plain("#t { font: italic 600 15px/20px serif; }");
    check(plain.sheet.diagnostics().empty() && plain.diagnostics.empty(), "plain: clean");
    check(plain.value("font-style") == "italic" && plain.value("font-weight") == "600" &&
              plain.value("font-size") == "15px" && plain.value("line-height") == "20px" &&
              plain.value("font-family") == "serif",
          "plain font computes the five longhands");

    // A later longhand still wins over the shorthand; `font` resets what it omits.
    const Computed later("#t { font: bold 12px serif; font-weight: 300; line-height: 2; }");
    check(later.value("font-weight") == "300" && later.value("line-height") == "2" &&
              later.value("font-size") == "12px",
          "later longhands win over font");

    const Computed with_var(
        "#t { --mono: \"JetBrains Mono\", monospace; --s: 13px; font: 500 var(--s)/1.4 var(--mono); }");
    check(with_var.sheet.diagnostics().empty() && with_var.diagnostics.empty(),
          "var(): no diagnostics");
    check(with_var.value("font-weight") == "500" && with_var.value("font-size") == "13px" &&
              with_var.value("line-height") == "1.4" &&
              with_var.value("font-family") == "\"JetBrains Mono\", monospace",
          "var() inside font resolves at computed-value time: " + with_var.value("font-size") +
              " / " + with_var.value("font-family"));

    const Computed whole("#t { --f: italic 14px/1.2 serif; font: var(--f); }");
    check(whole.value("font-style") == "italic" && whole.value("line-height") == "1.2",
          "a whole-value var() expands as the shorthand");

    const Computed bad("#t { --f: caption; font: var(--f); font-size: 9px; }");
    check(!bad.diagnostics.empty(), "an unsupported substituted value is diagnosed once resolved");
    check(bad.value("font-size") == "9px", "the invalid font leaves the later longhand alone");
}

} // namespace

int main() {
    test_expansion();
    test_rejections();
    test_cascade_and_var();
    if (failures != 0) {
        tessera::testing::err() << "style_font_shorthand: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "style_font_shorthand: ok\n";
    return 0;
}
