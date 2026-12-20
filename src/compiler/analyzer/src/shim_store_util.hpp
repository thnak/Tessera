// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/module_ast.hpp"

#include <memory>
#include <string>
#include <utility>

// AST helpers shared by the two halves of the zustand `create` shim (shim_store.cpp,
// shim_store_rewrite.cpp). Not installed.
namespace tessera::compiler::jsx::shim {

template<typename F> void visit_jsx(const JsxNode& node, const F& visit);

template<typename F> void visit_expr(const Expr& expr, const F& visit) {
    visit(expr);
    for (const ExprPtr& operand : expr.operands) {
        if (operand) {
            visit_expr(*operand, visit);
        }
    }
    for (const ObjectProperty& property : expr.properties) {
        if (property.value) {
            visit_expr(*property.value, visit);
        }
    }
    if (expr.spread_base) {
        visit_expr(*expr.spread_base, visit);
    }
    for (const ExprPtr& part : expr.spread_parts) {
        if (part) {
            visit_expr(*part, visit);
        }
    }
    for (const ExprPtr& key : expr.computed_keys) {
        if (key) {
            visit_expr(*key, visit);
        }
    }
    if (expr.jsx) {
        visit_jsx(*expr.jsx, visit);
    }
}

template<typename F> void visit_jsx(const JsxNode& node, const F& visit) {
    for (const JsxAttribute& attribute : node.attributes) {
        if (attribute.expr) {
            visit_expr(*attribute.expr, visit);
        }
    }
    for (const JsxPtr& child : node.children) {
        if (child) {
            visit_jsx(*child, visit);
        }
    }
    if (node.expr) {
        visit_expr(*node.expr, visit);
    }
}

inline bool is_identifier(const Expr* expr, std::string_view name) {
    return expr != nullptr && expr->kind == ExprKind::Identifier && expr->text == name;
}

inline ExprPtr make_ident(std::string name, Span span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Identifier;
    expr->span = span;
    expr->text = std::move(name);
    return expr;
}

inline ExprPtr make_member(ExprPtr object, std::string name, Span span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Member;
    expr->span = span;
    expr->text = std::move(name);
    expr->height = object->height + 1;
    expr->operands.push_back(std::move(object));
    return expr;
}

inline ExprPtr make_call(ExprPtr callee, Span span) {
    auto expr = std::make_unique<Expr>();
    expr->kind = ExprKind::Call;
    expr->span = span;
    expr->height = callee->height + 1;
    expr->operands.push_back(std::move(callee));
    return expr;
}

inline Statement make_const(std::string name, ExprPtr init, Span span) {
    Statement statement;
    statement.kind = StatementKind::Const;
    statement.span = span;
    statement.names.push_back(std::move(name));
    statement.init = std::move(init);
    return statement;
}

} // namespace tessera::compiler::jsx::shim
