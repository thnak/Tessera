// SPDX-License-Identifier: MIT
//
// The font properties of issue #1310 that join the registry: `font-kerning` (applied through the
// OpenType `kern` feature) and `font-optical-sizing`, `font-size-adjust`, `font-stretch`,
// `font-synthesis`, `font-variation-settings` (validated and computed only). Grammar, inheritance,
// `@supports`, and the feature the kerning value produces.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/text/font_features.hpp"

#include <string>

namespace {

using namespace tessera::ui::style;
namespace text = tessera::ui::text;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

const PropertyRegistry registry;

bool accepts(const std::string& property, const std::string& value) {
    const PropertyExpansionResult result = registry.expand(Declaration{property, value, false, 0});
    return result.diagnostics.empty() && !result.declarations.empty();
}

bool supported(const std::string& condition) {
    const SupportsParseResult parsed = parse_supports_condition(condition);
    return parsed.ok && evaluate_supports(parsed.condition, registry);
}

} // namespace

int main() {
    check(accepts("font-kerning", "auto") && accepts("font-kerning", "NONE") &&
              accepts("font-kerning", "normal") && !accepts("font-kerning", "off"),
          "font-kerning");
    check(accepts("font-optical-sizing", "none") && !accepts("font-optical-sizing", "normal"),
          "font-optical-sizing");
    check(accepts("font-stretch", "condensed") && accepts("font-stretch", "75%") &&
              accepts("font-stretch", "normal") && !accepts("font-stretch", "-5%") &&
              !accepts("font-stretch", "wide") && !accepts("font-stretch", "75"),
          "font-stretch");
    check(accepts("font-size-adjust", "none") && accepts("font-size-adjust", "0.5") &&
              accepts("font-size-adjust", "from-font") &&
              accepts("font-size-adjust", "cap-height 0.7") && !accepts("font-size-adjust", "-1") &&
              !accepts("font-size-adjust", "big") && !accepts("font-size-adjust", "cap-height"),
          "font-size-adjust");
    check(accepts("font-synthesis", "none") && accepts("font-synthesis", "weight style") &&
              accepts("font-synthesis", "small-caps") &&
              !accepts("font-synthesis", "weight weight") &&
              !accepts("font-synthesis", "none weight") && !accepts("font-synthesis", "bold"),
          "font-synthesis");
    check(accepts("font-variation-settings", "normal") &&
              accepts("font-variation-settings", "\"wght\" 700") &&
              accepts("font-variation-settings", "\"wght\" 700, \"wdth\" 87.5") &&
              !accepts("font-variation-settings", "wght 700") &&
              !accepts("font-variation-settings", "\"weight\" 700") &&
              !accepts("font-variation-settings", "\"wght\"") &&
              !accepts("font-variation-settings", "\"wght\" 700,"),
          "font-variation-settings");
    check(accepts("font-kerning", "var(--k)"), "a var() value is accepted at parse time");

    for (const char* name : {"font-kerning", "font-optical-sizing", "font-size-adjust",
                             "font-stretch", "font-synthesis", "font-variation-settings"}) {
        const PropertyInfo* info = registry.find(name);
        check(info != nullptr && info->inherited,
              std::string(name) + " is registered and inherits");
    }
    check(registry.find("font-kerning")->initial == "auto" &&
              registry.find("font-stretch")->initial == "normal" &&
              registry.find("font-synthesis")->initial == "weight style small-caps position",
          "initial values");
    check(supported("(font-kerning: none)") && !supported("(font-kerning: off)") &&
              supported("(font-stretch: 80%)") &&
              supported("(font-variation-settings: \"wght\" 300)"),
          "@supports answers from the same grammar");

    // font-kerning reaches the shaper's feature list; `font-feature-settings` overrides it.
    const auto kern = text::font_feature_tag('k', 'e', 'r', 'n');
    const auto has = [&](const text::FontFeatures& features, std::uint32_t value) {
        for (std::size_t i = 0; i < features.count; ++i) {
            if (features.items[i].tag == kern) {
                return features.items[i].value == value;
            }
        }
        return false;
    };
    const auto features_of = [](std::string_view kerning, std::string_view settings = {}) {
        text::FontVariantValues values;
        values.kerning = kerning;
        values.settings = settings;
        return text::parse_font_features(values);
    };
    check(has(features_of("none"), 0), "font-kerning: none turns kern off");
    check(has(features_of("normal"), 1), "font-kerning: normal turns kern on");
    check(features_of("auto").empty() &&
              text::parse_font_features(text::FontVariantValues{}).empty(),
          "auto leaves the shaper's default (no feature)");
    check(has(features_of("none", "\"kern\" 1"), 1),
          "font-feature-settings overrides font-kerning");

    return failures == 0 ? 0 : 1;
}
