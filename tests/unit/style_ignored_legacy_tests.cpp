// SPDX-License-Identifier: MIT

// Legacy declarations accepted and ignored silently (issue #1883): font smoothing hints and the
// `clip` half of the visually-hidden idiom. A real typo of a neighbour still reports.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <string>
#include <string_view>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "style_ignored_legacy: " << message << "\n";
        ++failures;
    }
}

void test_ignored_without_diagnostic() {
    const style::PropertyRegistry registry;
    for (const std::string_view property :
         {"-webkit-font-smoothing", "-moz-osx-font-smoothing", "clip", "-WEBKIT-Font-Smoothing"}) {
        const auto result =
            registry.expand(style::Declaration{std::string(property), "antialiased", false, 0});
        check(result.declarations.empty() && result.diagnostics.empty(),
              std::string(property) + ": ignored, no declaration, no diagnostic");
        check(registry.supported(property), std::string(property) + ": @supports answers true");
    }
    const auto clip = registry.expand(style::Declaration{"clip", "rect(0 0 0 0)", false, 0});
    check(clip.declarations.empty() && clip.diagnostics.empty(), "clip: rect() is ignored");
}

void test_neighbours_still_report() {
    const style::PropertyRegistry registry;
    for (const std::string_view property :
         {"-webkit-font-smoothin", "clip-rule", "font-smoothing"}) {
        const auto result =
            registry.expand(style::Declaration{std::string(property), "auto", false, 0});
        check(result.diagnostics.size() == 1 &&
                  result.diagnostics[0].kind == style::StyleDiagnosticKind::UnsupportedProperty,
              std::string(property) + ": still an unsupported property");
    }
}

void test_in_a_stylesheet() {
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "#t { -webkit-font-smoothing: antialiased; -moz-osx-font-smoothing: grayscale; "
        "position: absolute; width: 1px; height: 1px; overflow: hidden; clip: rect(0 0 0 0); }");
    check(sheet.diagnostics().empty(), "the visually-hidden rule compiles without a diagnostic");
    style::StyleNode node;
    node.set_tag("view");
    node.set_id("t");
    const style::ComputedStyle computed = style::compute_style(
        nullptr, sheet.cascade(node), nullptr, nullptr, &sheet.property_registrations());
    const auto width = computed.find("width");
    check(width != nullptr && *width == "1px", "the other declarations still apply");
    check(computed.find("clip") == nullptr, "clip has no computed value");
}

} // namespace

int main() {
    test_ignored_without_diagnostic();
    test_neighbours_still_report();
    test_in_a_stylesheet();
    if (failures != 0) {
        tessera::testing::err() << "style_ignored_legacy: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "style_ignored_legacy: ok\n";
    return 0;
}
