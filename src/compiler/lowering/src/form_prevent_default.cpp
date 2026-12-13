// SPDX-License-Identifier: MIT

// The action scans behind the `<form onSubmit={(e) => ...}>` idiom (issue #1140 item 3): whether
// the lowered handler reads its parameter anywhere but through `e.preventDefault()`, and the
// removal of those no-op requests. Split out of `component_lowering.cpp` when that file reached
// the 500-line hard limit again; the subject is the lowered actions, not the attributes.

#include "form_prevent_default_internal.hpp"

#include <string>

namespace tessera::compiler::lowering::internal {
namespace {

bool expr_reads_param(const ir::Expr* expr, std::string_view param) {
    if (expr == nullptr) {
        return false;
    }
    // A read of the parameter is a `Ref` of it or of a dotted field of it (`e`, `e.value`).
    if (expr->kind == ir::ExprKind::Ref &&
        (expr->id == param || expr->id.rfind(std::string(param) + ".", 0) == 0)) {
        return true;
    }
    for (const ir::ExprPtr& operand : expr->operands) {
        if (operand && expr_reads_param(operand.get(), param)) {
            return true;
        }
    }
    for (const ir::TemplatePart& part : expr->parts) {
        if (part.expr && expr_reads_param(part.expr.get(), param)) {
            return true;
        }
    }
    for (const ir::RecordField& field : expr->fields) {
        if (field.value && expr_reads_param(field.value.get(), param)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool actions_read_param(const std::vector<ir::Action>& actions, std::string_view param) {
    for (const ir::Action& action : actions) {
        if (expr_reads_param(action.value.get(), param) ||
            expr_reads_param(action.guard.get(), param)) {
            return true;
        }
        for (const ir::ExprPtr& arg : action.args) {
            if (expr_reads_param(arg.get(), param)) {
                return true;
            }
        }
        if (actions_read_param(action.then_actions, param) ||
            actions_read_param(action.else_actions, param) ||
            actions_read_param(action.catch_actions, param) ||
            actions_read_param(action.finally_actions, param)) {
            return true;
        }
    }
    return false;
}

bool has_form_prevent_default_action(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::PreventDefault ||
            has_form_prevent_default_action(action.then_actions) ||
            has_form_prevent_default_action(action.else_actions) ||
            has_form_prevent_default_action(action.catch_actions) ||
            has_form_prevent_default_action(action.finally_actions)) {
            return true;
        }
    }
    return false;
}

void drop_form_prevent_default_actions(std::vector<ir::Action>& actions) {
    for (auto iterator = actions.begin(); iterator != actions.end();) {
        if (iterator->kind == ir::ActionKind::PreventDefault) {
            iterator = actions.erase(iterator);
            continue;
        }
        drop_form_prevent_default_actions(iterator->then_actions);
        drop_form_prevent_default_actions(iterator->else_actions);
        drop_form_prevent_default_actions(iterator->catch_actions);
        drop_form_prevent_default_actions(iterator->finally_actions);
        ++iterator;
    }
}

} // namespace tessera::compiler::lowering::internal
