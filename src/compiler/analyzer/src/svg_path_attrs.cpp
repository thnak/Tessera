// SPDX-License-Identifier: MIT

#include "svg_attributes.hpp"
#include "svg_geometry.hpp"
#include "svg_path_attrs.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

namespace tessera::compiler::jsx::shim {
namespace {

JsxAttribute string_attribute(std::string name, std::string value, Span span) {
    JsxAttribute attribute;
    attribute.name = std::move(name);
    attribute.name_span = span;
    attribute.span = span;
    attribute.kind = JsxAttrKind::String;
    attribute.string_value = std::move(value);
    return attribute;
}

ExprPtr number_expr(double value, Span span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Number;
    expr->span = span;
    expr->number = value;
    expr->text = svg::format_number(value);
    return expr;
}

ExprPtr string_expr(std::string value, Span span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::String;
    expr->span = span;
    expr->text = std::move(value);
    return expr;
}

JsxAttribute number_attribute(std::string name, double value, Span span) {
    JsxAttribute attribute;
    attribute.name = std::move(name);
    attribute.name_span = span;
    attribute.span = span;
    attribute.kind = JsxAttrKind::Expression;
    attribute.expr = number_expr(value, span);
    return attribute;
}

} // namespace

ExprPtr svg_number_expr(double value, Span span) {
    return number_expr(value, span);
}

ExprPtr svg_string_expr(std::string value, Span span) {
    return string_expr(std::move(value), span);
}

bool contain_svg_absolute_layers(Expr& style, Span span, DiagnosticSink& sink) {
    if (style.kind != ExprKind::Object || style.spread_base != nullptr ||
        !style.computed_keys.empty()) {
        sink.error("TESSERA_JSX_SUBSET_SVG",
                   "the `style` of a multi-paint `<svg>` must be a plain object literal", span,
                   "write style={{ width: 24, height: 24 }}");
        return false;
    }
    const bool has_position =
        std::ranges::any_of(style.properties, [](const ObjectProperty& property) {
            return property.key == "position";
        });
    if (!has_position) {
        style.properties.insert(
            style.properties.begin(),
            ObjectProperty{"position", false, span, string_expr("relative", span)});
    }
    return true;
}

std::vector<JsxAttribute> svg_path_attributes(const SvgPaint& paint, const std::string& d,
                                              const std::string& box, Span span) {
    std::vector<JsxAttribute> out;
    out.push_back(string_attribute("d", d, span));
    out.push_back(string_attribute("viewBox", box, span));
    for (const std::string_view name : kSvgPaintNames) {
        const auto found = paint.find(std::string(name));
        if (found == paint.end()) {
            continue;
        }
        if (name == "strokeWidth") {
            double value = 0.0;
            svg::parse_number(found->second, value);
            out.push_back(number_attribute("strokeWidth", value, span));
        } else {
            out.push_back(string_attribute(std::string(name), found->second, span));
        }
    }
    if (const auto found = paint.find("className"); found != paint.end()) {
        out.push_back(string_attribute("className", found->second, span));
    }
    // Gradient paint servers resolved by the rewrite: the canonical descriptor strings the codegen
    // turns into the embedded document's `<defs>` (#1159).
    for (const std::string_view name : kSvgGradientProps) {
        const auto found = paint.find(std::string(name));
        if (found == paint.end()) {
            continue;
        }
        out.push_back(string_attribute(std::string(name), found->second, span));
    }
    // The opacities ride the same paint map but emit as number attributes (issue #1159);
    // `read_paint` already formatted them as plain numbers.
    for (const std::string_view name : kSvgOpacityNames) {
        const auto found = paint.find(std::string(name));
        if (found == paint.end()) {
            continue;
        }
        double value = 1.0;
        svg::parse_number(found->second, value);
        out.push_back(number_attribute(std::string(name), value, span));
    }
    return out;
}

std::optional<JsxAttribute> svg_size_style(const JsxAttribute* width, const JsxAttribute* height,
                                           Span span, DiagnosticSink& sink) {
    auto style = std::make_unique<Expr>();
    style->kind = ExprKind::Object;
    style->span = span;
    style->height = 2;
    for (const auto& [name, attribute] :
         {std::pair<const char*, const JsxAttribute*>{"width", width},
          std::pair<const char*, const JsxAttribute*>{"height", height}}) {
        if (attribute == nullptr) {
            continue;
        }
        const std::optional<std::string> text = literal(*attribute);
        double value = 0.0;
        if (!text || !svg::parse_number(*text, value)) {
            sink.error("TESSERA_JSX_SUBSET_SVG",
                       "`" + std::string(name) + "` of `<svg>` must be a plain number",
                       attribute->span, "write a number of dp, or size it with className");
            return std::nullopt;
        }
        style->properties.push_back(
            ObjectProperty{name, false, attribute->span, number_expr(value, span)});
    }
    JsxAttribute attribute;
    attribute.name = "style";
    attribute.name_span = span;
    attribute.span = span;
    attribute.kind = JsxAttrKind::Expression;
    attribute.expr = std::move(style);
    return attribute;
}

JsxAttribute svg_fill_style(Span span) {
    auto style = std::make_unique<Expr>();
    style->kind = ExprKind::Object;
    style->span = span;
    style->height = 2;
    const auto string_expr = [&](std::string text) {
        auto expr = std::make_unique<Expr>();
        expr->kind = ExprKind::String;
        expr->span = span;
        expr->text = std::move(text);
        return expr;
    };
    style->properties.push_back(ObjectProperty{"position", false, span, string_expr("absolute")});
    style->properties.push_back(ObjectProperty{"left", false, span, number_expr(0.0, span)});
    style->properties.push_back(ObjectProperty{"top", false, span, number_expr(0.0, span)});
    style->properties.push_back(ObjectProperty{"width", false, span, string_expr("100%")});
    style->properties.push_back(ObjectProperty{"height", false, span, string_expr("100%")});
    JsxAttribute attribute;
    attribute.name = "style";
    attribute.name_span = span;
    attribute.span = span;
    attribute.kind = JsxAttrKind::Expression;
    attribute.expr = std::move(style);
    return attribute;
}

} // namespace tessera::compiler::jsx::shim
