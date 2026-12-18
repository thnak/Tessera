// SPDX-License-Identifier: MIT

// ADR-140 sections 3.1 and 3.2 (#1797): the IR validation of function values (`lambda`, `invoke`),
// component values (`componentRef`) and JSX element values (`element`).

#include "validate_internal.hpp"

#include <algorithm>
#include <string>

namespace tessera::compiler::ir {

void validate_function_expr(ValidationContext& context, const ComponentScope& scope,
                            const LocalNames& locals, const Expr& expr, const SourceSpan& where) {
    switch (expr.kind) {
    case ExprKind::Lambda: {
        // A function value captures the render scope and binds its parameters over it when invoked.
        if (expr.operands.size() != 1) {
            context.report("TESSERA_IR_MALFORMED", "a lambda needs one body operand", where);
        }
        LocalNames inner = locals;
        if (!expr.id.empty()) {
            inner.push_back(expr.id);
        }
        for (const std::string& param : expr.params) {
            if (param.empty() || param.find('.') != std::string::npos ||
                std::find(inner.begin(), inner.end(), param) != inner.end()) {
                context.report("TESSERA_IR_MALFORMED",
                               "a lambda parameter is empty, dotted or duplicated", where);
                continue;
            }
            inner.push_back(param);
        }
        if (!expr.operands.empty()) {
            require_expr(context, scope, inner, expr.operands[0].get(), where, "a lambda body");
        }
        break;
    }
    case ExprKind::Invoke:
        // The callee is an expression, the rest arguments.
        if (expr.operands.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a function call needs a callee operand", where);
        }
        for (const auto& operand : expr.operands) {
            require_expr(context, scope, locals, operand.get(), where, "a call operand");
        }
        break;
    case ExprKind::ComponentRef:
        // A declared component used as a value.
        if (expr.id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a component reference needs a component id",
                           where);
        } else if (context.components.count(expr.id) == 0) {
            context.report("TESSERA_IR_UNRESOLVED", "unresolved component `" + expr.id + "`",
                           where);
        }
        break;
    case ExprKind::Element:
        // A JSX element as a value. The node template is built by the scene walk; require the
        // carrier and leave its own node validation to the template.
        if (!expr.element) {
            context.report("TESSERA_IR_MALFORMED", "an element value needs a node template", where);
        }
        break;
    default:
        break;
    }
}

} // namespace tessera::compiler::ir
