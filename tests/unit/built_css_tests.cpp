// SPDX-License-Identifier: MIT
//
// CSS as a utility-class or preprocessor build emits it (ADR-058 section 1 class C): escaped class
// names, constant `calc()`, `rem`, stacked shadows with `var()` fallbacks, flat-CSS diagnostics.
// docs/guides/tailwind-and-sass.md states what these cases promise.

#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <cmath>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::style::compile_stylesheet;
using tessera::ui::style::CompiledStyleSheet;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::parse_typed_value;
using tessera::ui::style::PropertyId;
using tessera::ui::style::StyleNode;
using tessera::ui::style::TypedTables;
using tessera::ui::style::Unit;
using tessera::ui::style::ValueTag;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "built_css: " << message << "\n";
        ++failures;
    }
}

bool near(float a, float b) {
    return std::abs(a - b) < 0.01f;
}

ComputedStyle style_of(const CompiledStyleSheet& sheet, std::initializer_list<const char*> classes,
                       const ComputedStyle* parent = nullptr) {
    StyleNode node;
    node.set_tag("div");
    for (const char* name : classes) {
        node.add_class(name);
    }
    return sheet.compute(node, parent);
}

std::string text_of(const ComputedStyle& style, const char* property) {
    const auto value = style.find(property);
    return value == nullptr ? std::string() : std::string(*value);
}

void expect_value(const ComputedStyle& style, const char* property, std::string_view expected) {
    check(text_of(style, property) == expected, std::string(property) + " is '" +
                                                    text_of(style, property) + "', expected '" +
                                                    std::string(expected) + "'");
}

void escaped_class_names_match() {
    const CompiledStyleSheet sheet = compile_stylesheet(R"(
        .md\:flex { order: 1; }
        .w-2\/3 { z-index: 2; }
        .w-\[72px\] { width: 72px; }
        .\!m-0 { height: 3px; }
        .\31 0 { max-width: 4px; }
    )");
    const ComputedStyle style = style_of(sheet, {"md:flex", "w-2/3", "w-[72px]", "!m-0", "10"});
    expect_value(style, "order", "1");
    expect_value(style, "z-index", "2");
    expect_value(style, "width", "72px");
    expect_value(style, "height", "3px");
    expect_value(style, "max-width", "4px");
}

void constant_math_folds() {
    TypedTables tables;
    const auto px = [&tables](PropertyId id, std::string_view text, float expected) {
        const auto value = parse_typed_value(id, text, tables);
        check(value && value->tag == ValueTag::Length && value->unit == Unit::Px &&
                  near(value->as_float(), expected),
              std::string(text) + " folds to a px length");
    };
    px(PropertyId::Width, "calc(0.25rem * 4)", 16.0f);
    px(PropertyId::PaddingTop, "calc(1px + 2px)", 3.0f);
    px(PropertyId::Height, "max(10px, calc(2 * 8px))", 16.0f);
    px(PropertyId::Width, "clamp(10px, 4px, 20px)", 10.0f);
    const auto percent = parse_typed_value(PropertyId::Width, "calc(2 / 3 * 100%)", tables);
    check(percent && percent->tag == ValueTag::Percent && near(percent->as_float(), 66.6667f),
          "a percentage folds");
    const auto pill =
        parse_typed_value(PropertyId::BorderTopLeftRadius, "calc(infinity * 1px)", tables);
    check(pill && pill->tag == ValueTag::Length && pill->as_float() > 1.0e7f,
          "calc(infinity * 1px) is a very large length");
    const auto opacity = parse_typed_value(PropertyId::Opacity, "50%", tables);
    check(opacity && opacity->tag == ValueTag::Number && near(opacity->as_float(), 0.5f),
          "a percent opacity is a number");
    const auto mixed = parse_typed_value(PropertyId::Width, "calc(100% - 8px)", tables);
    check(mixed && mixed->tag == ValueTag::Ref, "mixed units stay unfolded, for layout");
}

void declarations_are_accepted() {
    const CompiledStyleSheet sheet = compile_stylesheet(R"(
        .a {
            margin-block: 1px 2px;
            padding-block: 3px;
            grid-column: span 2 / span 2;
            background-image: linear-gradient(to right in srgb, red, blue);
            translate: calc(0.25rem * 5) calc(0.25rem * 3);
            transform: translate(1rem, 0);
        }
    )");
    check(sheet.diagnostics().empty(), "no diagnostics");
    const ComputedStyle style = style_of(sheet, {"a"});
    expect_value(style, "margin-top", "1px");
    expect_value(style, "margin-bottom", "2px");
    expect_value(style, "padding-top", "3px");
    expect_value(style, "padding-bottom", "3px");
}

void unsupported_forms_are_reported() {
    const CompiledStyleSheet nested = compile_stylesheet(R"(
        .a { order: 1; &:hover { order: 2; } z-index: 3; }
        .b { @supports (color: red) { order: 4; } z-index: 5; }
    )");
    check(nested.diagnostics().size() == 2, "one diagnostic per nested block");
    expect_value(style_of(nested, {"a"}), "order", "1");
    expect_value(style_of(nested, {"a"}), "z-index", "3");
    expect_value(style_of(nested, {"b"}), "z-index", "5");

    const CompiledStyleSheet math = compile_stylesheet(R"(
        .a { width: calc(8px * 2px); }
        .b { width: calc(var(--w) * 2); height: calc(2px * 2); }
    )");
    check(math.diagnostics().size() == 1, "only the calc() that is not a length is reported");
}

const LayoutBox* find(const LayoutResult& result, std::uint64_t id) {
    for (const LayoutBox& box : result.boxes) {
        if (box.id == id) {
            return &box;
        }
    }
    return nullptr;
}

void nth_child_keywords_select_every_other_child() {
    const CompiledStyleSheet sheet =
        compile_stylesheet(".r:nth-child(odd) { order: 1; } .r:nth-child(even) { z-index: 2; }");
    StyleNode parent;
    std::vector<StyleNode> rows(3);
    for (StyleNode& row : rows) {
        row.add_class("r");
        row.parent = &parent;
        parent.children().push_back(&row);
    }
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const ComputedStyle style = sheet.compute(rows[i], nullptr);
        const bool odd = i % 2 == 0;
        check((text_of(style, "order") == "1") == odd, "odd selects the 1st and 3rd child only");
        check((text_of(style, "z-index") == "2") != odd, "even selects the 2nd child only");
    }
}

// A column that sizes to its content counts each child after min-height and max-height.
void auto_height_uses_clamped_children() {
    const CompiledStyleSheet sheet = compile_stylesheet(R"(
        .root { display: flex; flex-direction: column; width: 100px; height: 300px; }
        .col { display: flex; flex-direction: column; }
        .low { height: 10px; min-height: 40px; }
        .high { height: 10px; max-height: 4px; }
    )");
    LayoutInput root;
    root.id = 1;
    root.style = style_of(sheet, {"root"});
    LayoutInput column{2, style_of(sheet, {"col"}, &root.style), {}, {}};
    column.children.push_back(LayoutInput{3, style_of(sheet, {"low"}, &column.style), {}, {}});
    column.children.push_back(LayoutInput{4, style_of(sheet, {"high"}, &column.style), {}, {}});
    root.children.push_back(column);
    const LayoutResult result = LayoutEngine().layout(root, LayoutViewport{100.0f, 300.0f});
    const LayoutBox* box = find(result, 2);
    check(box != nullptr && near(box->bounds.height, 44.0f),
          "the column is 40 + 4 high, not " + std::to_string(box->bounds.height));
}

} // namespace

int main() {
    escaped_class_names_match();
    constant_math_folds();
    declarations_are_accepted();
    unsupported_forms_are_reported();
    nth_child_keywords_select_every_other_child();
    auto_height_uses_clamped_children();
    if (failures == 0) {
        tessera::testing::out() << "built_css: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
