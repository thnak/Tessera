// SPDX-License-Identifier: MIT

// `Promise.all` / `race` / `allSettled` over a literal array of async service calls (ADR-124 slice
// 6): one `Join` action whose children are the awaited calls. The analysis
// (rules/async_join.cpp) already checked the shape, the bounds and the step typing; this turns it
// into the action and binds the destructured names.

#include "handler_control_internal.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kJoinRule =
    "a join is `await Promise.all([svc.a(), svc.b()])` over a literal array of 2 to 8 async "
    "service calls (ADR-124)";

} // namespace

bool is_join_call(const jsx::Expr& expr) {
    return expr.kind == jsx::ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
           expr.operands[0]->kind == jsx::ExprKind::Member &&
           expr.operands[0]->operands.size() == 1 && expr.operands[0]->operands[0] &&
           expr.operands[0]->operands[0]->kind == jsx::ExprKind::Identifier &&
           expr.operands[0]->operands[0]->text == "Promise" &&
           (expr.operands[0]->text == "all" || expr.operands[0]->text == "race" ||
            expr.operands[0]->text == "allSettled");
}

std::optional<ir::Action> lower_join_call(HookState& state, const jsx::Expr& call,
                                          ComponentNames& names) {
    if (call.operands.size() != 2 || !call.operands[1] ||
        call.operands[1]->kind != jsx::ExprKind::Array) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED", "this `Promise` form is not supported",
                  call.span, kJoinRule);
        return std::nullopt;
    }
    ir::Action join;
    join.kind = ir::ActionKind::Join;
    join.method = call.operands[0]->text;
    join.idempotent = true;
    for (const jsx::ExprPtr& member : call.operands[1]->operands) {
        std::optional<ir::Action> child =
            member ? lower_await_service_call(state, *member, names) : std::nullopt;
        if (!child) {
            return std::nullopt;
        }
        join.idempotent = join.idempotent && child->idempotent;
        join.then_actions.push_back(std::move(*child));
    }
    // The analysis compares service result types; a `fetch` member's written type is known here.
    if (join.method == "race" &&
        std::ranges::any_of(join.then_actions, [&join](const ir::Action& child) {
            return child.result_type != join.then_actions.front().result_type;
        })) {
        fail_hook(state, "TESSERA_JSX_ASYNC_JOIN", "`Promise.race` needs children of one type",
                  call.span, "race calls that return the same type");
        return std::nullopt;
    }
    return join;
}

bool bind_join_names(HookState& state, ir::Action& join, const std::vector<std::string>& bound,
                     ComponentNames& names, jsx::Span span) {
    for (const std::string& name : bound) {
        if (!usable_async_local(name)) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                      "`" + name +
                          "` cannot name a join result: it is a C++ keyword or a name the "
                          "generated code uses",
                      span, "rename the local");
            return false;
        }
    }
    if (join.method == "race") {
        if (bound.size() > 1) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED", "`Promise.race` resolves to one value", span,
                      kJoinRule);
            return false;
        }
        if (bound.size() == 1) {
            join.result = bound[0];
            join.result_type = join.then_actions.front().result_type;
        }
    } else if (!bound.empty()) {
        if (bound.size() != join.then_actions.size()) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                      "destructure one name per call of the `Promise` join", span, kJoinRule);
            return false;
        }
        for (std::size_t i = 0; i < bound.size(); ++i) {
            join.then_actions[i].result = bound[i];
        }
    }
    for (const std::string& name : bound) {
        names.add_local(name);
    }
    return true;
}

bool lower_join_const(HookState& state, const jsx::Expr& statement, ComponentNames& names,
                      std::vector<ir::Action>& actions) {
    const jsx::Expr& init = *statement.operands[0];
    const jsx::Expr* call =
        init.kind == jsx::ExprKind::Unary && init.text == "await" && init.operands.size() == 1
            ? init.operands[0].get()
            : nullptr;
    if (call == nullptr || !is_join_call(*call)) {
        if (statement.array_pattern.empty()) {
            return false; // an ordinary `const x = await svc.m()`
        }
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "array destructuring is only supported over an awaited `Promise` join",
                  statement.span, kJoinRule);
        return true;
    }
    std::optional<ir::Action> join = lower_join_call(state, *call, names);
    if (!join) {
        return true;
    }
    const std::vector<std::string> bound = statement.array_pattern.empty()
                                               ? std::vector<std::string>{statement.text}
                                               : statement.array_pattern;
    if (bind_join_names(state, *join, bound, names, statement.span)) {
        actions.push_back(std::move(*join));
    }
    return true;
}

bool bind_join_arrow(HookState& state, ir::Action& join, const jsx::Expr& arrow,
                     ComponentNames& names) {
    if (arrow.params.empty()) {
        return true;
    }
    return bind_join_names(state, join, arrow.params, names, arrow.span);
}

} // namespace tessera::compiler::lowering::internal
