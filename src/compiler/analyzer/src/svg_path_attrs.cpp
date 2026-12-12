// SPDX-License-Identifier: MIT

#include "svg_geometry.hpp"
#include "svg_path_attrs.hpp"

#include <array>
#include <memory>
#include <utility>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::array<std::string_view, 6> kPaintNames = {
    "fill", "stroke", "strokeWidth", "strokeLinecap", "strokeLinejoin", "fillRule"};
constexpr std::array<std::string_view, 3> kOpacityNames = {"opacity", "fillOpacity",
                                                           "strokeOpacity"};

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

std::vector<JsxAttribute> svg_path_attributes(const SvgPaint& paint, const std::string& d,
                                              const std::string& box, Span span) {
    std::vector<JsxAttribute> out;
    out.push_back(string_attribute("d", d, span));
    out.push_back(string_attribute("viewBox", box, span));
    for (const std::string_view name : kPaintNames) {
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
    // The opacities ride the same paint map but emit as number attributes (issue #1159);
    // `read_paint` already formatted them as plain numbers.
    for (const std::string_view name : kOpacityNames) {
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
