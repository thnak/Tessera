// SPDX-License-Identifier: MIT

// Promise chains in a handler (ADR-124): `svc.m(a).then(r => ...).then(x => ...).catch(e => ...)
// .finally(() => ...)` lowers to the actions of an async handler task, the same ones an async
// `try`/`await` body is made of:
//
//   try { <await svc.m(a) as r>; <then step bodies, awaits of later steps> }
//   catch (e) { <catch body> } finally { <finally body> }
//
// so the generated coroutine, the cancellation and the error value are one mechanism, not two
// (docs/design/async.md). The analysis (rules/async_handler.cpp) already checked the shape, the
// bounds and the error route; this file turns the links into actions.

#include "handler_control_internal.hpp"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kChainRule =
    "a chain is `svc.method(...)` with `.then(r => ...)` steps, one `.catch(e => ...)` and an "
    "optional `.finally(() => ...)` (ADR-124)";

bool is_chain_method(std::string_view name) {
    return name == "then" || name == "catch" || name == "finally";
}

const jsx::Expr* receiver_of(const jsx::Expr& expr) {
    if (expr.kind != jsx::ExprKind::Call || expr.operands.empty() || !expr.operands[0] ||
        expr.operands[0]->kind != jsx::ExprKind::Member ||
        !is_chain_method(expr.operands[0]->text) || expr.operands[0]->operands.empty()) {
        return nullptr;
    }
    return expr.operands[0]->operands[0].get();
}

// The async service call an arrow returns as its whole concise body (`r => svc.next(r)`), or null.
const jsx::Expr* returned_service_call(HookState& state, const jsx::Expr& arrow) {
    if (arrow.arrow_block_body || arrow.operands.size() != 1 || !arrow.operands[0]) {
        return nullptr;
    }
    const jsx::Expr& body = *arrow.operands[0];
    if (body.kind != jsx::ExprKind::Call || body.operands.empty() || !body.operands[0] ||
        body.operands[0]->kind != jsx::ExprKind::Member || body.operands[0]->operands.empty() ||
        !body.operands[0]->operands[0] ||
        body.operands[0]->operands[0]->kind != jsx::ExprKind::Identifier) {
        return nullptr;
    }
    const rules::Symbol* receiver =
        state.context.analysis.find(body.operands[0]->operands[0]->text);
    return receiver != nullptr && receiver->kind == rules::SymbolKind::Service ? &body : nullptr;
}

} // namespace

bool is_chain_call(const jsx::Expr& expr) {
    return receiver_of(expr) != nullptr;
}

std::optional<ir::Action> lower_chain_action(HookState& state, const jsx::Expr& statement,
                                             const jsx::Expr& /*arrow*/, ComponentNames& names) {
    std::vector<const jsx::Expr*> links;
    const jsx::Expr* base = &statement;
    while (const jsx::Expr* receiver = receiver_of(*base)) {
        links.push_back(base);
        base = receiver;
    }
    std::reverse(links.begin(), links.end());

    ir::Action attempt;
    attempt.kind = ir::ActionKind::Try;
    // The step values are locals of the call that follows a step, not of the handler after the
    // chain.
    const std::size_t mark = names.local_count();
    std::optional<ir::Action> first;
    // A `fetch` chain's body read (`r => r.json<T>()`) is part of its first step.
    std::size_t consumed = 0;
    if (is_fetch_start(state, *base) && !links.empty()) {
        first = lower_fetch_step(state, *base, *links.front()->operands[1], names);
        consumed = 1;
    } else if (is_join_call(*base)) {
        first = lower_join_call(state, *base, names);
    } else {
        first = lower_await_service_call(state, *base, names);
    }
    if (!first) {
        return std::nullopt;
    }
    attempt.then_actions.push_back(std::move(*first));
    std::size_t last_await = 0; // the step whose value the next `.then` receives
    for (const jsx::Expr* link : std::span(links).subspan(consumed)) {
        const std::string& name = link->operands[0]->text;
        if (link->operands.size() != 2 || !link->operands[1] ||
            link->operands[1]->kind != jsx::ExprKind::Arrow) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED", "a chain link takes one arrow", link->span,
                      kChainRule);
            return std::nullopt;
        }
        const jsx::Expr& step = *link->operands[1];
        if (name == "then") {
            if (attempt.then_actions[last_await].kind == ir::ActionKind::Join) {
                if (!bind_join_arrow(state, attempt.then_actions[last_await], step, names)) {
                    return std::nullopt;
                }
            } else if (!step.params.empty()) {
                if (!usable_async_local(step.params[0])) {
                    fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                              "`" + step.params[0] +
                                  "` cannot name a step value: it is a C++ keyword or a name the "
                                  "generated code uses",
                              step.span, "rename the parameter");
                    return std::nullopt;
                }
                ir::Action& awaited = attempt.then_actions[last_await];
                if (awaited.result_type.empty() || awaited.result_type == "void") {
                    fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                              "the previous step returns no value for `" + step.params[0] + "`",
                              step.span, kChainRule);
                    return std::nullopt;
                }
                awaited.result = step.params[0];
                names.add_local(step.params[0]);
            }
            if (const jsx::Expr* next = returned_service_call(state, step)) {
                std::optional<ir::Action> call = lower_await_service_call(state, *next, names);
                if (!call) {
                    return std::nullopt;
                }
                attempt.then_actions.push_back(std::move(*call));
                last_await = attempt.then_actions.size() - 1;
                continue;
            }
            std::vector<ir::Action> body = lower_statements(state, step, step.operands.size());
            if (state.error) {
                return std::nullopt;
            }
            for (ir::Action& action : body) {
                attempt.then_actions.push_back(std::move(action));
            }
        } else if (name == "catch") {
            attempt.has_catch = true;
            if (!step.params.empty()) {
                if (!usable_async_local(step.params[0])) {
                    fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                              "`" + step.params[0] + "` cannot name the caught error", step.span,
                              "rename the parameter");
                    return std::nullopt;
                }
                attempt.result = step.params[0];
            }
            attempt.catch_actions = lower_statements(state, step, step.operands.size());
        } else {
            attempt.finally_actions = lower_statements(state, step, step.operands.size());
        }
        if (state.error) {
            return std::nullopt;
        }
    }
    names.truncate_locals(mark);
    return attempt;
}

} // namespace tessera::compiler::lowering::internal
