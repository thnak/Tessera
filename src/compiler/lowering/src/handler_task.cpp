// SPDX-License-Identifier: MIT

// `Task<T>` locals in async effects and handlers (issue #1524, ADR-104 decision 2):
//
//   const pending = api.load(id);   // a CreateTask action; a lazy runtime::Task<string>
//   const name = await pending;      // an Await `task` action on that local
//
// A task local is the TSX surface for "another Task<T>": the manifest's async method call is
// bound without awaiting it, then awaited later like any other step. The analyzer and validator
// already checked the binding is declared, placed at the top level or a try body, and awaited
// once; lowering records the local's manifest type and idempotence for the await.

#include "handler_control_internal.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kTaskRule =
    "write `const pending = svc.asyncMethod(args); ... await pending;` in an async body";

// The manifest method of `svc.asyncMethod(args)` when it is declared `async`, else null.
const services::ManifestMethod* async_service_method(HookState& state, const jsx::Expr& call) {
    if (call.kind != jsx::ExprKind::Call || call.operands.empty() || !call.operands[0] ||
        call.operands[0]->kind != jsx::ExprKind::Member || call.operands[0]->operands.size() != 1 ||
        !call.operands[0]->operands[0] ||
        call.operands[0]->operands[0]->kind != jsx::ExprKind::Identifier) {
        return nullptr;
    }
    const jsx::Expr& callee = *call.operands[0];
    const rules::Symbol* receiver = state.context.analysis.find(callee.operands[0]->text);
    if (receiver == nullptr || receiver->kind != rules::SymbolKind::Service) {
        return nullptr;
    }
    for (const rules::ServiceUseInfo& use : state.context.analysis.service_uses) {
        if (use.name == receiver->name && use.decl != nullptr) {
            const services::ManifestMethod* method = use.decl->find_method(callee.text);
            return method != nullptr && method->async ? method : nullptr;
        }
    }
    return nullptr;
}

} // namespace

bool lower_task_const(HookState& state, const jsx::Expr& statement, ComponentNames& names,
                      std::vector<ir::Action>& actions) {
    if (statement.kind != jsx::ExprKind::Const || statement.operands.size() != 1 ||
        !statement.operands[0]) {
        return false;
    }
    const jsx::Expr& init = *statement.operands[0];
    const services::ManifestMethod* method = async_service_method(state, init);
    if (method == nullptr) {
        return false;
    }
    if (!state.in_async_effect) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "a task local is only available in an async effect or handler", statement.span,
                  kTaskRule);
        return true;
    }
    if (!statement.array_pattern.empty() || statement.text.empty() ||
        !usable_async_local(statement.text)) {
        fail_hook(
            state, "TESSERA_IR_UNSUPPORTED",
            "`" + statement.text +
                "` cannot name a task local: it is a C++ keyword, a destructuring pattern, or "
                "a name the generated code uses",
            statement.span, "give the task a simple local name");
        return true;
    }
    for (const AsyncTaskLocal& local : state.task_locals) {
        if (local.name == statement.text) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                      "task local `" + statement.text + "` is already declared", statement.span,
                      "use a different name");
            return true;
        }
    }
    const jsx::Expr& callee = *init.operands[0];
    const rules::Symbol* receiver = state.context.analysis.find(callee.operands[0]->text);
    ir::Action action;
    action.kind = ir::ActionKind::CreateTask;
    action.target = "svc::" + receiver->name;
    action.callee = callee.text;
    action.result = statement.text;
    action.result_type = method->returns;
    for (std::size_t index = 1; index < init.operands.size(); ++index) {
        ir::ExprPtr argument = init.operands[index]
                                   ? lower_component_expression(state, *init.operands[index], names)
                                   : nullptr;
        if (!argument) {
            return true;
        }
        action.args.push_back(std::move(argument));
    }
    state.task_locals.push_back(
        AsyncTaskLocal{statement.text, method->returns, method->idempotent});
    actions.push_back(std::move(action));
    return true;
}

std::optional<ir::Action> lower_await_task(HookState& state, const jsx::Expr& statement) {
    const jsx::Expr* operand =
        statement.operands.size() == 1 ? statement.operands[0].get() : nullptr;
    if (operand == nullptr || operand->kind != jsx::ExprKind::Identifier) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "only `await sleep(ms)`, `await svc.method(...)` and `await task` can be awaited",
                  statement.span, kTaskRule);
        return std::nullopt;
    }
    for (auto it = state.task_locals.rbegin(); it != state.task_locals.rend(); ++it) {
        if (it->name != operand->text) {
            continue;
        }
        ir::Action action;
        action.kind = ir::ActionKind::Await;
        action.method = "task";
        action.target = it->name;
        action.result_type = it->type;
        action.idempotent = it->idempotent;
        return action;
    }
    fail_hook(state, "TESSERA_IR_UNSUPPORTED",
              "`await " + operand->text +
                  "` names no task local declared earlier in this async body",
              statement.span,
              "declare it with `const " + operand->text +
                  " = svc.asyncMethod(...);`, or await `sleep(ms)` / a service call directly");
    return std::nullopt;
}

} // namespace tessera::compiler::lowering::internal
