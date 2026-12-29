// SPDX-License-Identifier: MIT

#include "tessera/compiler/eval/payload_use.hpp"
#include "tessera/compiler/ir/expr.hpp"

#include <algorithm>

namespace tessera::compiler::eval {
namespace {

bool names(std::string_view id, std::string_view param) {
    return id == param ||
           (id.size() > param.size() && id.starts_with(param) && id[param.size()] == '.');
}

bool reads(const ir::Expr* expr, std::string_view param) {
    if (expr == nullptr) {
        return false;
    }
    const auto child = [&](const ir::ExprPtr& operand) { return reads(operand.get(), param); };
    return names(expr->id, param) || std::ranges::any_of(expr->operands, child) ||
           std::ranges::any_of(expr->parts, child, &ir::TemplatePart::expr) ||
           std::ranges::any_of(expr->fields, child, &ir::RecordField::value);
}

bool reads(const std::vector<ir::Action>& actions, std::string_view param) {
    return std::ranges::any_of(actions, [&](const ir::Action& action) {
        const auto arg = [&](const ir::ExprPtr& value) { return reads(value.get(), param); };
        return reads(action.value.get(), param) || reads(action.guard.get(), param) ||
               std::ranges::any_of(action.args, arg) || reads(action.then_actions, param) ||
               reads(action.else_actions, param) || reads(action.catch_actions, param) ||
               reads(action.finally_actions, param);
    });
}

bool stops_propagation(const std::vector<ir::Action>& actions) {
    return std::ranges::any_of(actions, [](const ir::Action& action) {
        return action.kind == ir::ActionKind::StopPropagation ||
               stops_propagation(action.then_actions) || stops_propagation(action.else_actions);
    });
}

} // namespace

bool runs_without_payload(const std::vector<ir::Action>& actions, std::string_view param) {
    return stops_propagation(actions) && !reads(actions, param);
}

} // namespace tessera::compiler::eval
