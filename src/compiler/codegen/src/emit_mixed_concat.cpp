// SPDX-License-Identifier: MIT

// Does this component contain a mixed string `+` (issue #1745)? Split out of
// `emit_component.cpp`, which is at its size budget: the format-helper decision
// (`needs_format`) lives here so the component emitter stays under the limit.

#include "codegen_internal.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// A mixed string `+` formats its number operand through the same per-file helpers (`"x" + n`,
// issue #1745), so a component whose only concatenation is mixed needs them emitted even with no
// interpolation and no substituting handler. Text-only concatenations never call `format_value`.
bool expr_mixed_concat(const ir::Expr* expr, const ir::Component& component,
                       const LocalBindings& locals) {
    if (expr == nullptr) {
        return false;
    }
    if (expr->kind == ir::ExprKind::Binary && expr->op == "+" && expr->operands.size() == 2 &&
        expr->operands[0] && expr->operands[1] &&
        (string_operand(*expr->operands[0], component, locals) !=
         string_operand(*expr->operands[1], component, locals))) {
        return true;
    }
    for (const ir::ExprPtr& operand : expr->operands) {
        if (expr_mixed_concat(operand.get(), component, locals)) {
            return true;
        }
    }
    for (const ir::TemplatePart& part : expr->parts) {
        if (expr_mixed_concat(part.expr.get(), component, locals)) {
            return true;
        }
    }
    for (const ir::RecordField& field : expr->fields) {
        if (expr_mixed_concat(field.value.get(), component, locals)) {
            return true;
        }
    }
    return false;
}

bool node_mixed_concat(const ir::Node& node, const ir::Component& component,
                       const LocalBindings& locals) {
    if (expr_mixed_concat(node.text.get(), component, locals)) {
        return true;
    }
    for (const auto& [name, value] : node.props) {
        (void)name;
        if (expr_mixed_concat(value.get(), component, locals)) {
            return true;
        }
    }
    for (const ir::Node& child : node.children) {
        if (node_mixed_concat(child, component, locals)) {
            return true;
        }
    }
    return false;
}

bool actions_mixed_concat(const std::vector<ir::Action>& actions, const ir::Component& component,
                          const LocalBindings& locals) {
    for (const ir::Action& action : actions) {
        if (expr_mixed_concat(action.value.get(), component, locals) ||
            expr_mixed_concat(action.guard.get(), component, locals) ||
            actions_mixed_concat(action.then_actions, component, locals) ||
            actions_mixed_concat(action.else_actions, component, locals) ||
            actions_mixed_concat(action.catch_actions, component, locals) ||
            actions_mixed_concat(action.finally_actions, component, locals)) {
            return true;
        }
        for (const ir::ExprPtr& arg : action.args) {
            if (expr_mixed_concat(arg.get(), component, locals)) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

bool component_mixed_concat(const ir::Component& component) {
    if (node_mixed_concat(component.root, component, {})) {
        return true;
    }
    for (const ir::Handler& handler : component.handlers) {
        if (actions_mixed_concat(handler.actions, component, {})) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::compiler::codegen::internal
