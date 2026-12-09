// SPDX-License-Identifier: MIT

// Small AST predicates and builders of the forms shim (shim_forms_jsx.cpp, shim_forms.cpp).
#pragma once

#include "shim_ast_build.hpp"
#include "shim_forms.hpp"

#include <memory>
#include <string>
#include <vector>

namespace tessera::compiler::jsx::shim::forms {

inline bool is_call_of(const Expr& expr, const std::string& name) {
    return !name.empty() && expr.kind == ExprKind::Call && !expr.operands.empty() &&
           expr.operands[0] && expr.operands[0]->kind == ExprKind::Identifier &&
           expr.operands[0]->text == name;
}

inline bool mentions(const Expr& expr, const std::string& name) {
    if (name.empty()) {
        return false;
    }
    if (expr.kind == ExprKind::Identifier && expr.text == name) {
        return true;
    }
    for (const ExprPtr& operand : expr.operands) {
        if (operand && mentions(*operand, name)) {
            return true;
        }
    }
    for (const ObjectProperty& member : expr.properties) {
        if (member.value && mentions(*member.value, name)) {
            return true;
        }
    }
    return false;
}

// `errors.x && <p/>`, `errors.x ? <p/> : null` and a bare `errors.x?.message`: what the Field
// shows.
inline bool is_error_block(const Expr& expr, const std::string& errors) {
    if (expr.kind == ExprKind::Binary && expr.text == "&&" && expr.operands.size() == 2) {
        return mentions(*expr.operands[0], errors);
    }
    if (expr.kind == ExprKind::Conditional && expr.operands.size() == 3) {
        return mentions(*expr.operands[0], errors) && expr.operands[2] &&
               expr.operands[2]->kind == ExprKind::Null;
    }
    return expr.kind == ExprKind::Member || expr.kind == ExprKind::OptionalMember;
}

inline JsxAttribute* find_attribute(JsxNode& node, std::string_view name) {
    for (JsxAttribute& attribute : node.attributes) {
        if (attribute.kind != JsxAttrKind::Spread && attribute.name == name) {
            return &attribute;
        }
    }
    return nullptr;
}

inline JsxAttribute expression_attribute(std::string name, ExprPtr value, const Span& span) {
    JsxAttribute attribute;
    attribute.name = std::move(name);
    attribute.name_span = span;
    attribute.span = span;
    attribute.kind = JsxAttrKind::Expression;
    attribute.expr = std::move(value);
    return attribute;
}

inline JsxAttribute string_attribute(std::string name, std::string value, const Span& span) {
    JsxAttribute attribute;
    attribute.name = std::move(name);
    attribute.name_span = span;
    attribute.span = span;
    attribute.kind = JsxAttrKind::String;
    attribute.string_value = std::move(value);
    return attribute;
}

inline JsxPtr make_element(std::string tag, const Span& span) {
    auto node = std::make_unique<JsxNode>();
    node->kind = JsxKind::Element;
    node->span = span;
    node->tag_span = span;
    node->tag = std::move(tag);
    node->height = 2;
    return node;
}

inline ExprPtr string_array(const std::vector<std::string>& values, const Span& span) {
    auto array = std::make_unique<Expr>();
    array->kind = ExprKind::Array;
    array->span = span;
    array->height = 2;
    for (const std::string& value : values) {
        array->operands.push_back(make_string(value, span));
    }
    return array;
}

inline std::string source_text(const Expr& expr) {
    return expr.kind == ExprKind::String ? expr.text : std::string();
}

inline ExprPtr member_of(std::string object, std::string property_name, const Span& span) {
    return make_member(make_identifier(std::move(object), span), std::move(property_name), span);
}

inline ExprPtr make_number(double value, std::string text, const Span& span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Number;
    expr->span = span;
    expr->number = value;
    expr->text = std::move(text);
    return expr;
}

inline TypePtr name_type(std::string text, const Span& span) {
    auto type = std::make_unique<TypeNode>();
    type->kind = TypeKind::Name;
    type->span = span;
    type->text = std::move(text);
    return type;
}

} // namespace tessera::compiler::jsx::shim::forms
