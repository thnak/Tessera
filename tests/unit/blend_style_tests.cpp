// SPDX-License-Identifier: MIT
//
// `mix-blend-mode` (Compositing 1 section 5): the keyword grammar shared by the declaration
// validator, `@supports` and the paint pass, the registry row (initial `normal`, not inherited),
// and the cascade through a stylesheet.

#include "tessera/foundation/value/blend_mode.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <string>

namespace {

using namespace tessera::ui::style;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

const PropertyRegistry registry;

bool accepts(const std::string& value) {
    const PropertyExpansionResult result =
        registry.expand(Declaration{"mix-blend-mode", value, false, 0});
    return result.diagnostics.empty() && !result.declarations.empty();
}

bool supported(const std::string& condition) {
    const SupportsParseResult parsed = parse_supports_condition(condition);
    return parsed.ok && evaluate_supports(parsed.condition, registry);
}

constexpr const char* kKeywords[] = {
    "normal",      "multiply",   "screen",     "overlay",    "darken",     "lighten",
    "color-dodge", "color-burn", "hard-light", "soft-light", "difference", "exclusion",
    "plus",        "hue",        "saturation", "color",      "luminosity"};

} // namespace

int main() {
    // Every keyword parses, round-trips, and is accepted by the registry and `@supports`.
    for (const char* keyword : kKeywords) {
        check(is_supported_blend_mode(keyword), std::string("supported keyword: ") + keyword);
        check(parse_blend_mode(keyword) != BlendMode::Normal || std::string(keyword) == "normal",
              std::string("parses past normal: ") + keyword);
        check(std::string(blend_mode_keyword(parse_blend_mode(keyword))) == keyword,
              std::string("round-trips: ") + keyword);
        check(accepts(keyword), std::string("registry accepts: ") + keyword);
        check(supported(std::string("(mix-blend-mode: ") + keyword + ")"),
              std::string("@supports accepts: ") + keyword);
    }
    check(parse_blend_mode("MULTIPLY") == BlendMode::Multiply, "keywords are case-insensitive");
    check(parse_blend_mode("  screen  ") == BlendMode::Screen, "surrounding space is trimmed");
    check(parse_blend_mode("luminosity") == BlendMode::Luminosity &&
              parse_blend_mode("color") == BlendMode::Color,
          "the non-separable keywords parse");

    // Outside the grammar: dropped by the registry, false in `@supports`, `normal` when parsed.
    for (const char* value :
         {"", "auto", "source-over", "multiply screen", "dark", "1", "url(x)"}) {
        check(!accepts(value), std::string("registry rejects: '") + value + "'");
        check(!is_supported_blend_mode(value), std::string("grammar rejects: '") + value + "'");
        check(parse_blend_mode(value) == BlendMode::Normal,
              std::string("unparsed reads normal: '") + value + "'");
    }
    check(!supported("(mix-blend-mode: bogus)"), "@supports rejects an unknown keyword");
    check(!supported("(mix-blend-mode: multiply screen)"), "@supports rejects two keywords");

    // The registry row: initial `normal`, not inherited (Compositing 1 section 5).
    const PropertyInfo* def = registry.find("mix-blend-mode");
    check(def != nullptr, "mix-blend-mode is registered");
    if (def != nullptr) {
        check(def->initial == "normal", "the initial value is normal");
        check(!def->inherited, "the property is not inherited");
    }

    // A stylesheet end to end: the declared value cascades, an invalid one keeps the initial.
    {
        const CompiledStyleSheet sheet = compile_stylesheet(".a { mix-blend-mode: multiply; }");
        check(sheet.diagnostics().empty(), "a stylesheet with mix-blend-mode compiles clean");
        StyleNode node;
        node.set_classes({"a"});
        const ComputedStyle style = sheet.compute(node, nullptr);
        const StyleValue value = style.find(PropertyId::MixBlendMode);
        check(value != nullptr && *value == "multiply", "the declared mode cascades");
    }
    {
        const CompiledStyleSheet sheet = compile_stylesheet(".a { mix-blend-mode: bogus; }");
        StyleNode node;
        node.set_classes({"a"});
        const ComputedStyle style = sheet.compute(node, nullptr);
        const StyleValue value = style.find(PropertyId::MixBlendMode);
        check(value == nullptr || *value == "normal", "an invalid mode keeps the initial normal");
    }

    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "blend_style: ok\n";
    return 0;
}
