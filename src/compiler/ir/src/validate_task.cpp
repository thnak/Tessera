// SPDX-License-Identifier: MIT

// `Task<T>` action shapes (issue #1524, ADR-104 decision 2; split from validate_actions.cpp when
// it reached the 500-line hard limit): `createTask` names a requirement, an async method, its
// arguments and the local/type; `Await` of `method` `task` names that local and optionally binds
// the awaited value. Task local scopes, single use and placement are `validate_async_use`.

#include "validate_internal.hpp"

#include <string_view>

namespace tessera::compiler::ir {
namespace {

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

} // namespace

void validate_await_task(ValidationContext& context, const Action& action, LocalNames& visible,
                         const SourceSpan& where) {
    if (action.target.empty() || !action.callee.empty() || !action.args.empty() || action.value ||
        !action.callback.empty() || action.guard) {
        context.report("TESSERA_IR_MALFORMED",
                       "an awaited task names its local and carries no arguments", where);
    }
    if (!action.result.empty() && action.result_type.empty()) {
        context.report("TESSERA_IR_MALFORMED",
                       "an awaited result `" + action.result + "` has no type", where);
    }
    if (!action.result.empty()) {
        visible.push_back(action.result);
    }
}

void validate_create_task(ValidationContext& context, const ComponentScope& scope,
                          const LocalNames& visible, const Action& action,
                          const SourceSpan& where) {
    if (!starts_with(action.target, "svc::") || scope.ids.count(action.target) == 0) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "task target `" + action.target + "` is not a service requirement", where);
    }
    if (action.callee.empty() || !action.method.empty() || !action.action.empty() || action.value ||
        !action.callback.empty() || action.guard || action.result.empty() ||
        action.result_type.empty()) {
        context.report("TESSERA_IR_MALFORMED",
                       "a task local names its async service method, its name and type", where);
    }
    for (const ExprPtr& arg : action.args) {
        require_expr(context, scope, visible, arg.get(), where, "a task call argument");
    }
}

} // namespace tessera::compiler::ir
