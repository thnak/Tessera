// SPDX-License-Identifier: MIT
//
// ADR-085 slice 6: theme tokens are parsed to typed values once when the theme is applied or
// switched, and `var()` reading a theme token resolves to that typed value. Computation after the
// switch parses nothing.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <string>
#include <string_view>

namespace {

using namespace tessera::ui::style;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "typed_theme_token: " << message << "\n";
        ++failures;
    }
}

bool no_parses() {
    return parse_count(ParseKind::Color) == 0 && parse_count(ParseKind::Length) == 0 &&
           parse_count(ParseKind::Number) == 0 && parse_count(ParseKind::Time) == 0;
}

constexpr std::string_view kThemes = R"json({
  "schemaVersion": 1,
  "themes": {
    "light": {
      "--gap": "12px",
      "--weight": "0.5",
      "--color-bg": "#102030",
      "--mode": "flex",
      "--dur": "100ms",
      "--angle": "45deg",
      "--deferred": "light-dark(#fff, #000)",
      "--window-background": "#ffffff",
      "--window-foreground": "#111111"
    },
    "dark": {
      "--gap": "20px",
      "--weight": "0.25",
      "--color-bg": "#f0f0f0",
      "--mode": "block",
      "--dur": "250ms",
      "--angle": "45deg",
      "--deferred": "light-dark(#fff, #000)",
      "--window-background": "#000000",
      "--window-foreground": "#f0f0f0"
    }
  }
})json";

constexpr std::string_view kCss = R"css(
.p {
  width: var(--gap);
  opacity: var(--weight);
  background-color: var(--color-bg);
  display: var(--mode);
  transition-duration: var(--dur);
  transform: rotate(var(--angle));
  border-top-color: var(--deferred);
}
)css";

void test_light_typed_and_no_steady_parses() {
    const auto asset = parse_theme_asset(kThemes);
    check(asset.has_value(), "theme asset parses");
    if (!asset) {
        return;
    }
    const PreparedStyleSheet base = prepare_stylesheet(kCss);
    const ColorRgba expected_bg = parse_color("#102030").color;

    reset_parse_counts();
    const PreparedStyleSheet light = prepare_theme_stylesheet(*asset, "light");
    if (kParseCountersEnabled) {
        check(parse_count(ParseKind::Color) == 3, "three colour tokens parse once");
        check(parse_count(ParseKind::Length) == 1, "one length token parses once");
        check(parse_count(ParseKind::Number) == 1, "one number token parses once");
        check(parse_count(ParseKind::Time) == 1, "one time token parses once");
    }

    CompiledStyleSheet sheet(base);
    reset_parse_counts();
    sheet.append_sheet(light, Origin::Theme);
    check(no_parses(), "applying the prepared theme parses nothing");

    StyleNode node;
    node.set_tag("div");
    node.add_class("p");
    reset_parse_counts();
    const ComputedStyle styled = sheet.compute(node, nullptr);
    // Every scalar token resolves from its prepared typed value without parsing; only the
    // deferred `light-dark()` token is typed when computed-value resolution substitutes it.
    if (kParseCountersEnabled) {
        check(parse_count(ParseKind::Length) == 0 && parse_count(ParseKind::Number) == 0 &&
                  parse_count(ParseKind::Time) == 0 && parse_count(ParseKind::Color) == 1,
              "computing the themed style parses only the deferred colour");
    }

    const auto width = styled.effective_typed(PropertyId::Width);
    check(width && width->tag == ValueTag::Length && width->as_float() == 12.0f,
          "width token resolves typed length");
    check(styled.find(PropertyId::Width) != nullptr &&
              std::string_view(*styled.find(PropertyId::Width)) == "12px",
          "width token text stays canonical");
    const auto opacity = styled.effective_typed(PropertyId::Opacity);
    check(opacity && opacity->tag == ValueTag::Number && opacity->as_float() == 0.5f,
          "opacity token resolves typed number");
    const auto bg = styled.typed_color(PropertyId::BackgroundColor);
    check(bg && bg->r == expected_bg.r && bg->g == expected_bg.g && bg->b == expected_bg.b &&
              bg->a == expected_bg.a,
          "colour token resolves typed colour");
    check(styled.typed_keyword(PropertyId::Display) == "flex",
          "keyword token resolves typed keyword");
    const auto duration = styled.effective_typed(PropertyId::TransitionDuration);
    check(duration && duration->tag == ValueTag::Time && duration->unit == Unit::Millis &&
              duration->as_float() == 100.0f,
          "time token resolves typed time");
    check(styled.find_typed(PropertyId::Transform).has_value(),
          "a nested var() is typed at computed-value time");
    check(styled.find(PropertyId::Transform) != nullptr &&
              *styled.find(PropertyId::Transform) == "rotate(45deg)",
          "the nested var() derives the same canonical text");
    const StyleValue deferred = styled.find(PropertyId::BorderTopColor);
    check(deferred != nullptr &&
              std::string_view(*deferred).find("light-dark(") == std::string_view::npos,
          "a deferred colour token still resolves through the colour pass");

    reset_parse_counts();
    for (int i = 0; i < 4; ++i) {
        StyleNode other;
        other.set_tag("div");
        other.add_class("p");
        (void)sheet.compute(other, nullptr);
    }
    check(no_parses(), "more nodes on the same theme parse nothing");
}

void test_theme_switch_retypes_tokens() {
    const auto asset = parse_theme_asset(kThemes);
    check(asset.has_value(), "theme asset parses");
    if (!asset) {
        return;
    }
    const PreparedStyleSheet base = prepare_stylesheet(kCss);
    const ColorRgba expected_bg = parse_color("#f0f0f0").color;

    reset_parse_counts();
    const PreparedStyleSheet dark = prepare_theme_stylesheet(*asset, "dark");
    if (kParseCountersEnabled) {
        check(parse_count(ParseKind::Color) == 3, "switch parses colour tokens once");
        check(parse_count(ParseKind::Length) == 1, "switch parses length token once");
        check(parse_count(ParseKind::Number) == 1, "switch parses number token once");
        check(parse_count(ParseKind::Time) == 1, "switch parses time token once");
    }

    CompiledStyleSheet sheet(base);
    reset_parse_counts();
    sheet.append_sheet(dark, Origin::Theme);
    check(no_parses(), "applying the switched theme parses nothing");

    StyleNode node;
    node.set_tag("div");
    node.add_class("p");
    reset_parse_counts();
    const ComputedStyle styled = sheet.compute(node, nullptr);
    if (kParseCountersEnabled) {
        check(parse_count(ParseKind::Length) == 0 && parse_count(ParseKind::Number) == 0 &&
                  parse_count(ParseKind::Time) == 0 && parse_count(ParseKind::Color) == 1,
              "computing after the switch parses only the deferred colour");
    }

    const auto width = styled.effective_typed(PropertyId::Width);
    check(width && width->tag == ValueTag::Length && width->as_float() == 20.0f,
          "switched width is typed length 20");
    const auto opacity = styled.effective_typed(PropertyId::Opacity);
    check(opacity && opacity->tag == ValueTag::Number && opacity->as_float() == 0.25f,
          "switched opacity is typed number 0.25");
    const auto bg = styled.typed_color(PropertyId::BackgroundColor);
    check(bg && bg->r == expected_bg.r && bg->g == expected_bg.g && bg->b == expected_bg.b &&
              bg->a == expected_bg.a,
          "switched colour is typed");
    check(styled.typed_keyword(PropertyId::Display) == "block", "switched keyword is typed");
    const auto duration = styled.effective_typed(PropertyId::TransitionDuration);
    check(duration && duration->unit == Unit::Millis && duration->as_float() == 250.0f,
          "switched time is typed 250ms");
}

} // namespace

int main() {
    test_light_typed_and_no_steady_parses();
    test_theme_switch_retypes_tokens();
    return failures == 0 ? 0 : 1;
}
