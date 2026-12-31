// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <string_view>

namespace {

using namespace tessera::ui::style;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "typed_inline_style: " << message << "\n";
        ++failures;
    }
}

bool no_parses() {
    return parse_count(ParseKind::Color) == 0 && parse_count(ParseKind::Length) == 0 &&
           parse_count(ParseKind::Number) == 0 && parse_count(ParseKind::Time) == 0;
}

bool same_color(const ColorRgba& a, const ColorRgba& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

} // namespace

int main() {
    const CompiledStyleSheet sheet(parse_stylesheet(".t { color: #123456; }"));
    {
        tessera::ui::Node node(1);
        node.set_element_kind("View");
        node.set_class_name("t");
        reset_parse_counts();
        const bool accepted = node.set_inline_style(PropertyId::Width, ComputedValue::px(12.0f));
        check(accepted, "static setter accepts the scalar");
        check(no_parses(), "static setter parses nothing");
        const auto declarations = node.inline_style();
        check(declarations.size() == 1, "one declaration stored");
        if (declarations.size() == 1) {
            check(declarations[0].property() == PropertyId::Width, "property id stored");
            check(declarations[0].typed().tag == ValueTag::Length, "length tag stored");
            check(declarations[0].typed().as_float() == 12.0f, "length value stored");
            check(declarations[0].name() == "width", "name kept readable");
            check(declarations[0].value().empty(),
                  "a typed declaration owns no canonical text (slice 7c)");
            check(inline_value_text(declarations[0].typed()) == "12px",
                  "canonical text is derived on demand");
        }
        SceneStyleTree tree(node);
        reset_parse_counts();
        const ComputedStyle style = tree.compute(sheet, node);
        check(no_parses(), "static inline style computes without parsing");
        const auto width = style.effective_typed(PropertyId::Width);
        check(width && width->tag == ValueTag::Length && width->as_float() == 12.0f,
              "static inline width is typed");
        check(style.find(PropertyId::Width) != nullptr &&
                  std::string_view(*style.find(PropertyId::Width)) == "12px",
              "static inline width text matches");
    }
    {
        tessera::ui::Node node(2);
        node.set_element_kind("View");
        node.set_class_name("t");
        reset_parse_counts();
        const bool accepted = node.set_inline_style(PropertyId::Opacity, std::string_view(" 0.5 "));
        check(accepted, "dynamic setter accepts text");
        if (kParseCountersEnabled) {
            check(parse_count(ParseKind::Number) == 1, "dynamic setter parses once at call");
            check(parse_count(ParseKind::Color) == 0 && parse_count(ParseKind::Length) == 0 &&
                      parse_count(ParseKind::Time) == 0,
                  "dynamic setter parses only the number");
        }
        const auto declarations = node.inline_style();
        check(declarations.size() == 1, "one dynamic declaration stored");
        if (declarations.size() == 1) {
            check(declarations[0].property() == PropertyId::Opacity, "dynamic property id");
            check(declarations[0].typed().tag == ValueTag::Number, "dynamic value typed");
            check(declarations[0].typed().as_float() == 0.5f, "dynamic value parsed");
            check(declarations[0].name() == "opacity", "dynamic name");
            check(declarations[0].value().empty(), "dynamic typed declaration owns no text");
            check(inline_value_text(declarations[0].typed()) == "0.5", "dynamic canonical text");
        }
        SceneStyleTree tree(node);
        reset_parse_counts();
        const ComputedStyle style = tree.compute(sheet, node);
        check(no_parses(), "dynamic inline style computes without parsing");
        const auto opacity = style.effective_typed(PropertyId::Opacity);
        check(opacity && opacity->tag == ValueTag::Number && opacity->as_float() == 0.5f,
              "dynamic inline opacity is typed");
    }
    {
        tessera::ui::Node node(3);
        reset_parse_counts();
        const bool accepted =
            node.set_inline_style(PropertyId::Height, ComputedValue::percent(50.0f));
        check(accepted, "percent static setter accepted");
        check(no_parses(), "percent static setter parses nothing");
        const auto declarations = node.inline_style();
        check(declarations.size() == 1 && declarations[0].value().empty() &&
                  declarations[0].typed().tag == ValueTag::Percent &&
                  inline_value_text(declarations[0].typed()) == "50%",
              "percent factory stores the typed value and derives text");
    }
    {
        // Slice 7b: inline keyword/colour/aggregate values are self-contained typed values.
        tessera::ui::Node node(5);
        node.set_element_kind("View");
        node.set_class_name("t");
        reset_parse_counts();
        check(node.set_inline_style(PropertyId::Display, std::string_view(" flex ")),
              "keyword setter accepts text");
        check(no_parses(), "keyword parse does not touch the scalar counters");
        const auto declarations = node.inline_style();
        check(declarations.size() == 1 && declarations[0].typed().tag == ValueTag::InlineKeyword,
              "keyword stored as an inline keyword");
        if (declarations.size() == 1) {
            check(inline_value_text(declarations[0].typed()) == "flex",
                  "keyword text is derived lower-case");
        }
        SceneStyleTree tree(node);
        reset_parse_counts();
        const ComputedStyle style = tree.compute(sheet, node);
        check(no_parses(), "inline keyword computes without parsing");
        check(style.typed_keyword(PropertyId::Display) == "flex", "inline keyword reads typed");
    }
    {
        tessera::ui::Node node(6);
        node.set_element_kind("View");
        node.set_class_name("t");
        reset_parse_counts();
        check(node.set_inline_style(PropertyId::Color, std::string_view("#ff0000")),
              "colour setter accepts text");
        if (kParseCountersEnabled) {
            check(parse_count(ParseKind::Color) == 1, "colour parses once at the call");
        }
        const auto declarations = node.inline_style();
        check(declarations.size() == 1 && declarations[0].typed().tag == ValueTag::InlineColor,
              "colour stored as an inline colour");
        if (declarations.size() == 1) {
            check(inline_value_text(declarations[0].typed()) == "rgb(255, 0, 0)",
                  "colour text is derived from the float entry");
        }
        SceneStyleTree tree(node);
        reset_parse_counts();
        const ComputedStyle style = tree.compute(sheet, node);
        check(no_parses(), "inline colour computes without parsing");
        const auto color = style.typed_color(PropertyId::Color);
        check(color && same_color(*color, ColorRgba{1.0f, 0.0f, 0.0f, 1.0f}),
              "inline colour reads the typed RGBA");
    }
    {
        tessera::ui::Node node(7);
        node.set_element_kind("View");
        node.set_class_name("t");
        reset_parse_counts();
        check(node.set_inline_style(PropertyId::Transform, std::string_view("rotate(90deg)")),
              "aggregate setter accepts text");
        const auto declarations = node.inline_style();
        check(declarations.size() == 1 && declarations[0].typed().tag == ValueTag::InlineRef,
              "aggregate stored as an inline reference");
        if (declarations.size() == 1) {
            check(inline_value_text(declarations[0].typed()) == "rotate(90deg)",
                  "aggregate text comes from the inline table");
        }
        SceneStyleTree tree(node);
        reset_parse_counts();
        const ComputedStyle style = tree.compute(sheet, node);
        check(no_parses(), "inline aggregate computes without parsing");
        check(style.aggregate(PropertyId::Transform) != nullptr, "inline transform resolves typed");
        const auto effective = style.effective_typed(PropertyId::Transform);
        check(effective && effective->tag == ValueTag::InlineRef, "inline transform effective tag");
    }
    {
        // Slice 7b builders: a generated or production caller stores keyword/colour values directly
        // with no text parse, and a repeated declaration is accepted but dirties nothing.
        tessera::ui::Node node(9);
        node.set_element_kind("View");
        node.set_class_name("t");
        reset_parse_counts();
        check(node.set_inline_style(PropertyId::Display, inline_keyword_value("Flex")),
              "inline keyword builder accepted");
        check(node.set_inline_style(PropertyId::Color,
                                    inline_color_value(ColorRgba{0.0f, 1.0f, 0.0f, 1.0f})),
              "inline colour builder accepted");
        check(no_parses(), "inline builders parse nothing");
        const auto declarations = node.inline_style();
        check(declarations.size() == 2, "two built declarations stored");
        for (const auto& declaration : declarations) {
            if (declaration.property() == PropertyId::Display) {
                check(declaration.typed().tag == ValueTag::InlineKeyword &&
                          declaration.value().empty() &&
                          inline_value_text(declaration.typed()) == "flex",
                      "built keyword is lower-case and self-contained");
            } else if (declaration.property() == PropertyId::Color) {
                check(declaration.typed().tag == ValueTag::InlineColor &&
                          inline_value_text(declaration.typed()) == "rgb(0, 255, 0)",
                      "built colour text is derived from its float entry");
            }
        }
        SceneStyleTree tree(node);
        reset_parse_counts();
        const ComputedStyle style = tree.compute(sheet, node);
        check(no_parses(), "built inline values compute without parsing");
        check(style.typed_keyword(PropertyId::Display) == "flex", "built keyword reads typed");
        const auto color = style.typed_color(PropertyId::Color);
        check(color && same_color(*color, ColorRgba{0.0f, 1.0f, 0.0f, 1.0f}),
              "built colour reads typed");

        tessera::ui::NodeMetadata metadata;
        const tessera::ui::StyleWrite first =
            metadata.set_inline_style(PropertyId::Display, std::string_view("flex"));
        const tessera::ui::StyleWrite same =
            metadata.set_inline_style(PropertyId::Display, std::string_view("flex"));
        check(first.accepted && first.dirty == tessera::ui::Dirty::Style && same.accepted &&
                  same.dirty == tessera::ui::Dirty::Clean,
              "a repeated inline keyword declaration is clean");
    }
    {
        // Text-as-input path (Studio preview, hot reload, interpreter): the declaration keeps the
        // borrowed authored text, and a typed declaration still removes by its canonical name.
        tessera::ui::Node node(10);
        node.set_element_kind("View");
        node.set_class_name("t");
        check(node.set_inline_style_text("width", "10px"), "text-as-input setter accepted");
        check(node.set_inline_style(PropertyId::Color, std::string_view("#00ff00")),
              "typed colour beside text declaration accepted");
        const auto declarations = node.inline_style();
        check(declarations.size() == 2 && !declarations[0].is_typed() &&
                  declarations[0].name() == "width" && declarations[0].value() == "10px",
              "a text declaration stores the borrowed pair");
        SceneStyleTree tree(node);
        reset_parse_counts();
        const ComputedStyle style = tree.compute(sheet, node);
        const auto width = style.find(PropertyId::Width);
        check(width != nullptr && std::string_view(*width) == "10px",
              "text inline width reaches the cascade");
        const auto color = style.typed_color(PropertyId::Color);
        check(color && same_color(*color, ColorRgba{0.0f, 1.0f, 0.0f, 1.0f}),
              "typed inline colour reaches the cascade beside a text declaration");
        check(node.remove_inline_style("color"),
              "a typed declaration removes by its canonical name");
        check(node.inline_style().size() == 1 && node.inline_style()[0].name() == "width",
              "removing the typed declaration keeps the text declaration");
    }
    {
        // A hole (var()) stays a borrowed text declaration with a readable value; a
        // relative unit is typed with its unit (ADR-085 slice 7f).
        tessera::ui::Node node(8);
        check(node.set_inline_style(PropertyId::Width, std::string_view("calc(var(--w) + 1px)")),
              "hole falls back to text");
        const auto declarations = node.inline_style();
        check(declarations.size() == 1 && !declarations[0].is_typed() &&
                  declarations[0].value() == "calc(var(--w) + 1px)",
              "raw fallback keeps the borrowed text and typed tag None");
        tessera::ui::Node em_node(9);
        check(em_node.set_inline_style(PropertyId::Width, std::string_view("2em")),
              "relative unit is typed inline");
        const auto em_declarations = em_node.inline_style();
        check(em_declarations.size() == 1 && em_declarations[0].is_typed() &&
                  em_declarations[0].typed().unit == tessera::ui::style::Unit::Em,
              "relative unit keeps its unit in the inline value");
    }
    {
        // Two typed declarations, removal and update: no owned text array is needed and the
        // remaining declaration still reads back its typed value.
        tessera::ui::Node node(4);
        check(node.set_inline_style(PropertyId::Width, ComputedValue::px(24.0f)),
              "first typed declaration accepted");
        check(node.set_inline_style(PropertyId::Opacity, std::string_view("0.75")),
              "second typed declaration accepted");
        check(node.remove_inline_style("width"), "first typed declaration removed");
        const auto declarations = node.inline_style();
        check(declarations.size() == 1, "one declaration remains");
        if (declarations.size() == 1) {
            check(declarations[0].property() == PropertyId::Opacity, "remaining property id");
            check(declarations[0].typed().tag == ValueTag::Number &&
                      declarations[0].typed().as_float() == 0.75f,
                  "remaining typed value");
            check(inline_value_text(declarations[0].typed()) == "0.75",
                  "remaining value text is derived");
        }
        check(node.set_inline_style(PropertyId::Opacity, std::string_view("0.25")),
              "typed declaration updated");
        const auto updated = node.inline_style();
        check(updated.size() == 1 && inline_value_text(updated[0].typed()) == "0.25" &&
                  updated[0].typed().as_float() == 0.25f,
              "replacement stores the new typed value");
    }
    return failures == 0 ? 0 : 1;
}
