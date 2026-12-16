// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/parse_counters.hpp"
#include "tessera/ui/style/scene_style.hpp"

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
            check(declarations[0].property == PropertyId::Width, "property id stored");
            check(declarations[0].typed.tag == ValueTag::Length, "length tag stored");
            check(declarations[0].typed.as_float() == 12.0f, "length value stored");
            check(declarations[0].name == "width", "name kept readable");
            check(declarations[0].value == "12px", "canonical text kept readable");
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
        check(parse_count(ParseKind::Number) == 1, "dynamic setter parses once at call");
        check(parse_count(ParseKind::Color) == 0 && parse_count(ParseKind::Length) == 0 &&
                  parse_count(ParseKind::Time) == 0,
              "dynamic setter parses only the number");
        const auto declarations = node.inline_style();
        check(declarations.size() == 1, "one dynamic declaration stored");
        if (declarations.size() == 1) {
            check(declarations[0].property == PropertyId::Opacity, "dynamic property id");
            check(declarations[0].typed.tag == ValueTag::Number, "dynamic value typed");
            check(declarations[0].typed.as_float() == 0.5f, "dynamic value parsed");
            check(declarations[0].name == "opacity", "dynamic name");
            check(declarations[0].value == "0.5", "dynamic canonical text");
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
        check(declarations.size() == 1 && declarations[0].value == "50%" &&
                  declarations[0].typed.tag == ValueTag::Percent,
              "percent factory stores text and tag");
    }
    {
        // Two typed declarations move from the inline canonical-text slot to the side table, and
        // removing one keeps the other's value view valid.
        tessera::ui::Node node(4);
        check(node.set_inline_style(PropertyId::Width, ComputedValue::px(24.0f)),
              "first typed declaration accepted");
        check(node.set_inline_style(PropertyId::Opacity, std::string_view("0.75")),
              "second typed declaration accepted");
        check(node.remove_inline_style("width"), "first typed declaration removed");
        const auto declarations = node.inline_style();
        check(declarations.size() == 1, "one declaration remains");
        if (declarations.size() == 1) {
            check(declarations[0].property == PropertyId::Opacity, "remaining property id");
            check(declarations[0].typed.tag == ValueTag::Number &&
                      declarations[0].typed.as_float() == 0.75f,
                  "remaining typed value");
            check(declarations[0].value == "0.75", "remaining canonical text survives the removal");
        }
        check(node.set_inline_style(PropertyId::Opacity, std::string_view("0.25")),
              "typed declaration updated");
        const auto updated = node.inline_style();
        check(updated.size() == 1 && updated[0].value == "0.25" &&
                  updated[0].typed.as_float() == 0.25f,
              "replacement keeps canonical text and typed value");
    }
    return failures == 0 ? 0 : 1;
}
