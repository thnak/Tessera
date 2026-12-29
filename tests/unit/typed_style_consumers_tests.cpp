// SPDX-License-Identifier: MIT
//
// ADR-085 slice 4: migrated paint, layout, text and a11y consumers read the typed style delta
// (and the registry's typed initials) without parsing the text projection on the steady path.
// Deterministic: no clock, fonts, network or GPU.

#include "../../src/ui/paint/paint_properties.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cmath>
#include <cstdint>
#include <string_view>

namespace {

using namespace tessera::ui::style;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "typed_style_consumers: " << message << "\n";
    }
    return condition;
}

bool no_parses() {
    return parse_count(ParseKind::Color) == 0 && parse_count(ParseKind::Length) == 0 &&
           parse_count(ParseKind::Number) == 0 && parse_count(ParseKind::Time) == 0;
}

constexpr std::string_view kSheet = R"css(
.t {
  color: #123456;
  background-color: rgba(10, 20, 30, 0.5);
  border-top-color: #abcdef;
  border-top-style: solid;
  border-top-width: 3px;
  padding-left: 8px;
  opacity: 0.5;
  width: 120px;
  height: 50%;
  margin-top: 2px;
  display: flex;
  position: absolute;
  direction: rtl;
  font-size: 20px;
  line-height: 1.5;
  letter-spacing: 2px;
  word-spacing: 4px;
  font-weight: 700;
  text-transform: uppercase;
  white-space: nowrap;
  text-indent: 6px;
  line-clamp: 2;
  text-align: right;
}
.layout {
  display: flex;
  width: 100px;
  height: 50px;
  padding: 4px;
  margin: 2px;
  opacity: 0.5;
  font-size: 12px;
  line-height: 18px;
  letter-spacing: 1px;
  font-weight: 600;
  text-transform: none;
  white-space: normal;
}
.var {
  --w: 14px;
  width: var(--w);
}
.plain {
}
.child {
  width: 50px;
  height: 20px;
}
)css";

ComputedStyle compute_for(const CompiledStyleSheet& sheet, const char* class_name) {
    StyleNode node;
    node.set_tag("div");
    node.set_class_text(class_name);
    return sheet.compute(node, nullptr);
}

bool typed_readers_and_defaults() {
    const CompiledStyleSheet sheet(parse_stylesheet(kSheet));
    const ComputedStyle styled = compute_for(sheet, "t");
    const ColorRgba color = parse_color("#123456").color;
    const ColorRgba background = parse_color("rgba(10, 20, 30, 0.5)").color;
    const ColorRgba border = parse_color("#abcdef").color;
    bool ok = expect(styled.typed_color(PropertyId::Color) &&
                         styled.typed_color(PropertyId::Color)->r == color.r &&
                         styled.typed_color(PropertyId::Color)->g == color.g &&
                         styled.typed_color(PropertyId::Color)->b == color.b &&
                         styled.typed_color(PropertyId::Color)->a == color.a,
                     "typed colour resolves through the sheet's colour table");
    ok = expect(styled.typed_color(PropertyId::BackgroundColor) &&
                    styled.typed_color(PropertyId::BackgroundColor)->a == background.a,
                "typed float colour keeps its exact alpha") &&
         ok;
    ok = expect(styled.typed_color(PropertyId::BorderTopColor) &&
                    styled.typed_color(PropertyId::BorderTopColor)->g == border.g,
                "typed border colour reads the same table") &&
         ok;
    ok = expect(styled.typed_keyword(PropertyId::Display) == "flex" &&
                    styled.typed_keyword(PropertyId::Position) == "absolute" &&
                    styled.typed_keyword(PropertyId::Direction) == "rtl" &&
                    styled.typed_keyword(PropertyId::TextTransform) == "uppercase" &&
                    styled.typed_keyword(PropertyId::WhiteSpace) == "nowrap",
                "typed keywords resolve allocation-free table text") &&
         ok;
    const auto width = styled.effective_typed(PropertyId::Width);
    const auto height = styled.effective_typed(PropertyId::Height);
    const auto opacity = styled.effective_typed(PropertyId::Opacity);
    const auto weight = styled.effective_typed(PropertyId::FontWeight);
    ok = expect(width && width->tag == ValueTag::Length && width->as_float() == 120.0f,
                "typed width length") &&
         ok;
    ok = expect(height && height->tag == ValueTag::Percent && height->as_float() == 50.0f,
                "typed height percentage") &&
         ok;
    ok = expect(opacity && opacity->tag == ValueTag::Number && opacity->as_float() == 0.5f,
                "typed opacity number") &&
         ok;
    ok = expect(weight && weight->tag == ValueTag::Number && weight->as_float() == 700.0f,
                "typed font weight") &&
         ok;

    // An undeclared property reads the registry's typed initial, not parse_typed_value at use time.
    const ComputedStyle plain = compute_for(sheet, "plain");
    const ColorRgba black = parse_color("black").color;
    const auto display = plain.typed_keyword(PropertyId::Display);
    const auto default_width = plain.effective_typed(PropertyId::Width);
    const auto default_margin = plain.effective_typed(PropertyId::MarginTop);
    const auto default_font = plain.effective_typed(PropertyId::FontSize);
    ok = expect(plain.typed_color(PropertyId::Color) &&
                    plain.typed_color(PropertyId::Color)->r == black.r &&
                    plain.typed_color(PropertyId::Color)->a == black.a,
                "the default colour is typed") &&
         ok;
    ok = expect(plain.typed_keyword(PropertyId::BorderTopColor) == "currentcolor",
                "the default currentColor keyword is typed") &&
         ok;
    ok = expect(display == "inline" && plain.typed_keyword(PropertyId::Position) == "static" &&
                    plain.typed_keyword(PropertyId::Direction) == "ltr",
                "default layout keywords are typed") &&
         ok;
    ok = expect(default_width && default_width->tag == ValueTag::Keyword &&
                    plain.typed_keyword(PropertyId::Width) == "auto",
                "the default width is a typed keyword") &&
         ok;
    ok = expect(default_margin && default_margin->tag == ValueTag::Number &&
                    default_margin->as_float() == 0.0f,
                "the default margin is a typed number") &&
         ok;
    ok = expect(default_font && default_font->tag == ValueTag::Length &&
                    default_font->as_float() == 16.0f,
                "the default font-size is a typed length") &&
         ok;

    if (kParseCountersEnabled) {
        reset_parse_counts();
        (void)compute_for(sheet, "t");
        ok = expect(no_parses(), "computing a typed style parses no style value") && ok;
    }

    // A var() substitution re-types at computed-value time (ADR-085 slice 7f): the resolved width
    // is a typed length and the text view is derived, not stored.
    const ComputedStyle from_var = compute_for(sheet, "var");
    const auto var_width = from_var.effective_typed(PropertyId::Width);
    ok = expect(var_width && var_width->tag == ValueTag::Length && var_width->as_float() == 14.0f &&
                    from_var.find(PropertyId::Width) != nullptr &&
                    *from_var.find(PropertyId::Width) == "14px",
                "a var()-resolved value is re-typed at computed-value time") &&
         ok;
    return ok;
}

bool paint_and_text_read_typed_values_without_parsing() {
    const CompiledStyleSheet sheet(parse_stylesheet(kSheet));
    const ComputedStyle styled = compute_for(sheet, "t");
    const ComputedStyle plain = compute_for(sheet, "plain");
    if (!kParseCountersEnabled) {
        return true;
    }
    reset_parse_counts();
    const tessera::rendering::rhi::Color current =
        tessera::ui::paint::detail::current_color(styled);
    (void)tessera::ui::paint::detail::background_color(styled, current);
    (void)tessera::ui::paint::detail::opacity_value(styled);
    (void)tessera::ui::paint::detail::border_widths(styled, {0.0f, 0.0f, 100.0f, 100.0f});
    (void)tessera::ui::paint::detail::border_colors(styled, current);
    (void)tessera::ui::paint::detail::uniform_radius(styled, {0.0f, 0.0f, 100.0f, 100.0f});
    (void)tessera::ui::paint::detail::clips_children(styled);
    (void)tessera::ui::paint::detail::font_size_value(styled);
    (void)tessera::ui::paint::detail::font_weight_value(styled);
    bool ok = expect(no_parses(), "paint helpers parse no style value for a typed style");
    // Defaults take the same typed path.
    (void)tessera::ui::paint::detail::current_color(plain);
    (void)tessera::ui::paint::detail::background_color(plain, current);
    (void)tessera::ui::paint::detail::border_widths(plain, {0.0f, 0.0f, 100.0f, 100.0f});
    ok = expect(no_parses(), "paint helpers parse nothing for an undeclared style") && ok;

    reset_parse_counts();
    const tessera::ui::text::TextStyle text = tessera::ui::text::text_style_from(styled);
    ok = expect(text.font_size == 20.0f && text.line_height == 30.0f &&
                    text.letter_spacing == 2.0f && text.word_spacing == 4.0f &&
                    text.font_weight == 700 && text.text_indent == 6.0f && text.max_lines == 2 &&
                    text.text_transform == tessera::ui::text::TextTransform::Uppercase &&
                    text.white_space == tessera::ui::text::WhiteSpace::NoWrap,
                "text style reads the typed scalar and keyword declarations") &&
         ok;
    const tessera::ui::text::TextStyle plain_text = tessera::ui::text::text_style_from(plain);
    ok = expect(plain_text.font_size == 16.0f && plain_text.font_weight == 400,
                "text style reads typed defaults") &&
         ok;
    ok = expect(no_parses(), "text style parses nothing for typed styles and defaults") && ok;
    return ok;
}

bool layout_reads_typed_values_without_parsing() {
    const CompiledStyleSheet sheet(parse_stylesheet(kSheet));
    const ComputedStyle styled = compute_for(sheet, "t");
    const ComputedStyle plain = compute_for(sheet, "plain");
    const ComputedStyle from_var = compute_for(sheet, "var");
    if (!kParseCountersEnabled) {
        return true;
    }
    const ComputedStyle child_style = compute_for(sheet, "child");
    const auto run = [&child_style](const ComputedStyle& style) {
        LayoutInput root;
        root.id = 1;
        root.style = style;
        root.style.set("display", "flex");
        root.style.set("flex-direction", "column");
        LayoutInput child;
        child.id = 2;
        child.style = child_style;
        root.children.push_back(std::move(child));
        const LayoutEngine engine;
        return engine.layout(root, LayoutViewport{200.0f, 120.0f});
    };
    (void)styled;
    reset_parse_counts();
    const LayoutResult result = run(plain);
    bool ok = expect(result.boxes.size() == 2, "layout produces root and child boxes");
    ok = expect(no_parses(), "layout parses nothing for typed defaults") && ok;

    // The var()-resolved width is typed, so layout reads it without parsing either.
    reset_parse_counts();
    LayoutInput var_root;
    var_root.id = 10;
    var_root.style = from_var;
    var_root.style.set("flex-direction", "column");
    const LayoutEngine engine;
    const LayoutResult var_result = engine.layout(var_root, LayoutViewport{200.0f, 120.0f});
    ok = expect(!var_result.boxes.empty() &&
                    std::abs(var_result.boxes.front().bounds.width - 14.0f) < 0.01f && no_parses(),
                "a var()-resolved width lays out from the typed value without parsing") &&
         ok;
    return ok;
}

bool hand_built_typed_style_reads_without_parsing() {
    if (!kParseCountersEnabled) {
        return true;
    }
    const PropertyRegistry registry;
    ComputedStyle style = registry.initial_style();
    style.set_typed(PropertyId::Display, inline_keyword_value("flex"));
    style.set_typed(PropertyId::FlexDirection, inline_keyword_value("column"));
    style.set_typed(PropertyId::Position, inline_keyword_value("absolute"));
    style.set_typed(PropertyId::Direction, inline_keyword_value("ltr"));
    style.set_typed(PropertyId::Width, ComputedValue::px(120.0f));
    style.set_typed(PropertyId::Height, ComputedValue::px(50.0f));
    style.set_typed(PropertyId::PaddingLeft, ComputedValue::px(8.0f));
    style.set_typed(PropertyId::MarginTop, ComputedValue::px(2.0f));
    style.set_typed(PropertyId::BorderTopWidth, ComputedValue::px(3.0f));
    style.set_typed(PropertyId::BorderTopStyle, inline_keyword_value("solid"));
    style.set_typed(PropertyId::BorderTopLeftRadius, ComputedValue::px(4.0f));
    style.set_typed(PropertyId::FontSize, ComputedValue::px(20.0f));
    style.set_typed(PropertyId::LineHeight, ComputedValue::number(1.5f));
    style.set_typed(PropertyId::LetterSpacing, ComputedValue::px(2.0f));
    style.set_typed(PropertyId::WordSpacing, ComputedValue::px(4.0f));
    style.set_typed(PropertyId::FontWeight, ComputedValue::number(700.0f));
    style.set_typed(PropertyId::TextTransform, inline_keyword_value("uppercase"));
    style.set_typed(PropertyId::WhiteSpace, inline_keyword_value("nowrap"));
    style.set_typed(PropertyId::Opacity, ComputedValue::number(0.5f));
    style.set_typed(PropertyId::Color, inline_color_value(ColorRgba{0.2f, 0.3f, 0.4f, 1.0f}));
    style.set_typed(PropertyId::BackgroundColor,
                    inline_color_value(ColorRgba{0.1f, 0.2f, 0.3f, 0.5f}));
    style.set_typed(PropertyId::BorderTopColor,
                    inline_color_value(ColorRgba{0.6f, 0.7f, 0.8f, 1.0f}));
    style.set_typed(PropertyId::TextAlign, inline_keyword_value("right"));
    style.set_typed(PropertyId::OverflowX, inline_keyword_value("hidden"));
    style.set_typed(PropertyId::OverflowY, inline_keyword_value("hidden"));

    reset_parse_counts();
    LayoutInput root;
    root.id = 1;
    root.style = style;
    LayoutInput child;
    child.id = 2;
    child.style = style;
    root.children.push_back(std::move(child));
    const LayoutEngine engine;
    const LayoutResult layout = engine.layout(root, LayoutViewport{200.0f, 120.0f});
    bool ok = expect(layout.boxes.size() == 2, "a hand-built typed style lays out");

    const tessera::rendering::rhi::Color current = tessera::ui::paint::detail::current_color(style);
    (void)tessera::ui::paint::detail::background_color(style, current);
    (void)tessera::ui::paint::detail::opacity_value(style);
    (void)tessera::ui::paint::detail::border_widths(style, {0.0f, 0.0f, 100.0f, 100.0f});
    (void)tessera::ui::paint::detail::border_colors(style, current);
    (void)tessera::ui::paint::detail::uniform_radius(style, {0.0f, 0.0f, 100.0f, 100.0f});
    (void)tessera::ui::paint::detail::clips_children(style);
    (void)tessera::ui::paint::detail::font_size_value(style);
    (void)tessera::ui::paint::detail::font_weight_value(style);
    const tessera::ui::text::TextStyle text = tessera::ui::text::text_style_from(style);
    ok = expect(text.font_size == 20.0f && text.font_weight == 700 &&
                    text.text_transform == tessera::ui::text::TextTransform::Uppercase,
                "a hand-built typed style feeds text without parsing") &&
         ok;
    ok =
        expect(no_parses(), "layout, paint and text parse nothing from a hand-built typed style") &&
        ok;
    return ok;
}

} // namespace

int main() {
    bool ok = typed_readers_and_defaults();
    ok = paint_and_text_read_typed_values_without_parsing() && ok;
    ok = layout_reads_typed_values_without_parsing() && ok;
    ok = hand_built_typed_style_reads_without_parsing() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "typed_style_consumers: ok\n";
    return 0;
}
