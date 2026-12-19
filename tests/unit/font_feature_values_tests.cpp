// SPDX-License-Identifier: MIT
//
// `@font-feature-values` name resolution (issue #1031 part 1; CSS Fonts 4 section 6.8): the rule
// parser, the retained per-family table, the `font-variant-alternates` name lookup, and the
// text-layer seam that applies the resolved tags. Deterministic; no font file needed.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"
#include "tessera/ui/style/text/font_variant_alternates.hpp"
#include "tessera/ui/text/font_features.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace {

using namespace tessera::ui::style;
using tessera::ui::text::font_feature_tag;
using tessera::ui::text::FontFeatures;
using tessera::ui::text::resolve_font_features;
using tessera::ui::text::text_style_from;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "font_feature_values: " << message << "\n";
        ++failures;
    }
}

std::uint32_t setting_value(const std::vector<FontVariantAlternateSetting>& settings,
                            const char (&tag)[5]) {
    for (const FontVariantAlternateSetting& setting : settings) {
        if (setting.tag[0] == tag[0] && setting.tag[1] == tag[1] && setting.tag[2] == tag[2] &&
            setting.tag[3] == tag[3]) {
            return setting.value;
        }
    }
    return 0xFFFFFFFFU;
}

bool has_setting(const std::vector<FontVariantAlternateSetting>& settings, const char (&tag)[5]) {
    return setting_value(settings, tag) != 0xFFFFFFFFU;
}

std::uint32_t feature_value(const FontFeatures& features, const char (&tag)[5]) {
    const std::uint32_t wanted = font_feature_tag(tag[0], tag[1], tag[2], tag[3]);
    for (std::size_t i = 0; i < features.count; ++i) {
        if (features.items[i].tag == wanted) {
            return features.items[i].value;
        }
    }
    return 0xFFFFFFFFU;
}

// A block as the compiled sheet would hold it, for the style-layer lookup tests.
FontFeatureValuesTable example_table() {
    FontFeatureValuesTable table;
    table.insert("Fancy", FontFeatureValuesKind::Stylistic, "shiny", {2});
    table.insert("Fancy", FontFeatureValuesKind::Styleset, "nice-style", {3, 5});
    table.insert("Fancy", FontFeatureValuesKind::CharacterVariant, "alt", {7});
    table.insert("Fancy", FontFeatureValuesKind::Swash, "swirly", {4});
    table.insert("Fancy", FontFeatureValuesKind::Ornaments, "floral", {6});
    table.insert("Fancy", FontFeatureValuesKind::Annotation, "note", {1});
    return table;
}

void test_parser() {
    const StyleSheet sheet = parse_stylesheet("@font-feature-values \"Font One\" {"
                                              "  @stylistic { fancy: 2; }"
                                              "  @styleset { nice: 3, 5; }"
                                              "  @character-variant { alt: 7; }"
                                              "  @swash { swirly: 4; }"
                                              "  @ornaments { floral: 6; }"
                                              "  @annotation { note: 1; }"
                                              "}");
    check(sheet.at_rules.size() == 1, "the rule is parsed as one at-rule");
    const FontFeatureValuesParseResult parsed = parse_font_feature_values(sheet.at_rules[0]);
    check(parsed.ok, "a well-formed block parses");
    check(parsed.block.family == "font one", "the family is normalized: " + parsed.block.family);
    check(parsed.block.aliases.size() == 6, "every category entry is retained");
    check(parsed.block.aliases.size() == 6 &&
              parsed.block.aliases[1].kind == FontFeatureValuesKind::Styleset &&
              parsed.block.aliases[1].values.size() == 2,
          "a styleset name keeps its list of set indices");

    // Malformed or unknown entries are skipped; the rest survive.
    const StyleSheet tolerated = parse_stylesheet("@font-feature-values Font {"
                                                  "  @swash { broken: ; valid: 4; }"
                                                  "  @bogus { ignored: 1; }"
                                                  "}");
    const FontFeatureValuesParseResult partial = parse_font_feature_values(tolerated.at_rules[0]);
    check(partial.ok, "a malformed entry does not fail the block");
    check(partial.block.aliases.size() == 1 && partial.block.aliases[0].name == "valid",
          "only the well-formed entry is kept");

    // A rule with no family or no block is invalid.
    const StyleSheet no_family = parse_stylesheet("@font-feature-values { @swash { a: 1; } }");
    check(!parse_font_feature_values(no_family.at_rules[0]).ok, "a missing family is invalid");
    const StyleSheet no_block = parse_stylesheet("@font-feature-values Font;");
    check(!parse_font_feature_values(no_block.at_rules[0]).ok, "a missing block is invalid");
}

void test_compiled_retention() {
    const CompiledStyleSheet compiled = compile_stylesheet(
        "@font-feature-values Fancy { @stylistic { shiny: 2; } @styleset { nice: 3; } }");
    check(!compiled.font_feature_values().empty(), "the compiled sheet retains the table");
    check(compiled.font_feature_values().find("Fancy", FontFeatureValuesKind::Stylistic, "shiny") !=
              nullptr,
          "a name resolves for its family");
    check(compiled.font_feature_values().find("Other", FontFeatureValuesKind::Stylistic, "shiny") ==
              nullptr,
          "a name does not resolve for a different family");

    // A block inside a non-matching @media is dropped at resolve time; one that matches is kept.
    const CompiledStyleSheet narrow = compile_stylesheet(
        "@media (min-width: 2000px) { @font-feature-values Fancy { @swash { swirly: 4; } } }");
    check(narrow.font_feature_values().empty(), "a block in a non-matching @media is dropped");
    MediaContext wide;
    wide.viewport_width = 1200.0;
    const CompiledStyleSheet matched = compile_stylesheet(
        "@media (min-width: 1000px) { @font-feature-values Fancy { @swash { swirly: 4; } } }",
        Origin::Author, PropertyRegistry{}, wide);
    check(!matched.font_feature_values().empty(), "a block in a matching @media is kept");

    // Two rules for one family combine, and a repeated name keeps the later definition.
    const CompiledStyleSheet combined =
        compile_stylesheet("@font-feature-values Fancy { @swash { a: 1; b: 2; } }"
                           "@font-feature-values Fancy { @swash { b: 5; } @ornaments { c: 3; } }");
    const auto* b = combined.font_feature_values().find("Fancy", FontFeatureValuesKind::Swash, "b");
    check(b != nullptr && b->size() == 1 && b->front() == 5,
          "a repeated name keeps the last value");
    check(combined.font_feature_values().find("Fancy", FontFeatureValuesKind::Swash, "a") !=
                  nullptr &&
              combined.font_feature_values().find("Fancy", FontFeatureValuesKind::Ornaments, "c") !=
                  nullptr,
          "rules for one family combine");
}

void test_name_resolution() {
    const FontFeatureValuesTable table = example_table();

    const auto shiny = parse_font_variant_alternates("stylistic(shiny)", table, "Fancy");
    check(shiny && setting_value(*shiny, "salt") == 2,
          "a stylistic name applies salt with its value");

    const auto nice = parse_font_variant_alternates("styleset(nice-style)", table, "Fancy");
    check(nice && has_setting(*nice, "ss03") && has_setting(*nice, "ss05"),
          "a styleset name applies every mapped ssNN");

    const auto alt = parse_font_variant_alternates("character-variant(alt)", table, "Fancy");
    check(alt && has_setting(*alt, "cv07"), "a character-variant name applies cvNN");

    const auto swirly = parse_font_variant_alternates("swash(swirly)", table, "Fancy");
    check(swirly && setting_value(*swirly, "swsh") == 4 && setting_value(*swirly, "cswh") == 4,
          "a swash name applies swsh and cswh");

    const auto floral = parse_font_variant_alternates("ornaments(floral)", table, "Fancy");
    check(floral && setting_value(*floral, "ornm") == 6, "an ornaments name applies ornm");

    const auto note = parse_font_variant_alternates("annotation(note)", table, "Fancy");
    check(note && setting_value(*note, "nalt") == 1, "an annotation name applies nalt");

    // Names are case-insensitive and the family list is tried in order.
    const auto listed =
        parse_font_variant_alternates("STYLISTIC(SHINY)", table, "\"Other\", Fancy, sans-serif");
    check(listed && setting_value(*listed, "salt") == 2,
          "case-insensitive name on a later family in the computed list");

    const auto unknown = parse_font_variant_alternates("stylistic(missing)", table, "Fancy");
    check(unknown && unknown->empty(), "an unknown name selects nothing");
    const auto wrong_family = parse_font_variant_alternates("stylistic(shiny)", table, "Plain");
    check(wrong_family && wrong_family->empty(), "a name does not resolve for another family");

    // The integer form is unchanged, with or without a table.
    const auto integer =
        parse_font_variant_alternates("stylistic(2) styleset(1) swash(4)", table, "Plain");
    check(integer && setting_value(*integer, "salt") == 2 && has_setting(*integer, "ss01") &&
              setting_value(*integer, "swsh") == 4,
          "the integer form is unaffected by resolution");
    const auto without = parse_font_variant_alternates("stylistic(shiny)");
    check(without && without->empty(), "the table-less overload leaves a name unresolved");
}

void test_text_seam() {
    const FontFeatureValuesTable table = example_table();
    tessera::ui::style::ComputedStyle computed;
    computed.set("font-family", "Fancy, sans-serif");
    computed.set("font-variant-alternates", "stylistic(shiny) styleset(nice-style)");

    const tessera::ui::text::TextStyle style = text_style_from(computed, &table);
    const FontFeatures features = resolve_font_features(style.features);
    check(feature_value(features, "salt") == 2 && feature_value(features, "ss03") == 1 &&
              feature_value(features, "ss05") == 1,
          "resolved names reach TextStyle::features through text_style_from");

    // Without the table the same style selects nothing (the pre-#1031 behaviour).
    tessera::ui::style::ComputedStyle unresolved;
    unresolved.set("font-family", "Fancy, sans-serif");
    unresolved.set("font-variant-alternates", "stylistic(shiny)");
    check(resolve_font_features(text_style_from(unresolved).features).empty(),
          "a named argument without the table selects nothing");

    // A raw font-feature-settings value still overrides the resolved name (CSS order).
    tessera::ui::style::ComputedStyle overridden;
    overridden.set("font-family", "Fancy");
    overridden.set("font-variant-alternates", "stylistic(shiny)");
    overridden.set("font-feature-settings", "'salt' 0");
    check(feature_value(resolve_font_features(text_style_from(overridden, &table).features),
                        "salt") == 0,
          "font-feature-settings overrides a resolved alternates name");

    // End to end from source text: the compiled sheet's own table resolves the name.
    const CompiledStyleSheet compiled =
        compile_stylesheet("@font-feature-values Fancy { @character-variant { alt: 7; } }");
    tessera::ui::style::ComputedStyle from_source;
    from_source.set("font-family", "Fancy");
    from_source.set("font-variant-alternates", "character-variant(alt)");
    check(feature_value(resolve_font_features(
                            text_style_from(from_source, &compiled.font_feature_values()).features),
                        "cv07") == 1,
          "a name declared in a stylesheet reaches the features through the compiled table");
}

} // namespace

int main() {
    test_parser();
    test_compiled_retention();
    test_name_resolution();
    test_text_seam();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "font_feature_values: ok\n";
    return 0;
}
