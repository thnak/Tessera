// SPDX-License-Identifier: MIT

// Pre-order walks over the expressions and JSX of a component body, shared by the shim rewrites
// that look for a binding's uses (shim_blocker.cpp, shim_search_params.cpp, shim_navigate.cpp).
// The visitor returns false to stop descending into the node it just handled.
#pragma once

#include "tessera/compiler/jsx/module_ast.hpp"

namespace tessera::compiler::jsx::shim {

template<typename Visitor> void walk_jsx(JsxNode& node, Visitor& visit);

template<typename Visitor> void walk_expr(Expr& expr, Visitor& visit) {
    if (!visit(expr)) {
        return;
    }
    for (ExprPtr& operand : expr.operands) {
        if (operand) {
            walk_expr(*operand, visit);
        }
    }
    for (ObjectProperty& property : expr.properties) {
        if (property.value) {
            walk_expr(*property.value, visit);
        }
    }
    if (expr.spread_base) {
        walk_expr(*expr.spread_base, visit);
    }
    for (ExprPtr& part : expr.spread_parts) {
        if (part) {
            walk_expr(*part, visit);
        }
    }
    if (expr.jsx) {
        walk_jsx(*expr.jsx, visit);
    }
}

// `visit` is called with a `JsxNode&` for elements through `visit_jsx` (see walk_item), with an
// `Expr&` for every expression; both overloads must exist on the visitor.
template<typename Visitor> void walk_jsx(JsxNode& node, Visitor& visit) {
    if (!visit(node)) {
        return;
    }
    for (JsxAttribute& attribute : node.attributes) {
        if (attribute.expr) {
            walk_expr(*attribute.expr, visit);
        }
    }
    for (JsxPtr& child : node.children) {
        if (child) {
            walk_jsx(*child, visit);
        }
    }
    if (node.expr) {
        walk_expr(*node.expr, visit);
    }
}

template<typename Visitor> void walk_item(ModuleItem& item, Visitor& visit) {
    for (Statement& statement : item.body) {
        if (statement.init) {
            walk_expr(*statement.init, visit);
        }
    }
    if (item.returned) {
        walk_jsx(*item.returned, visit);
    }
}

} // namespace tessera::compiler::jsx::shim
