// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_blocker.hpp"
#include "shim_walk.hpp"

#include <iterator>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {
namespace {

constexpr std::string_view kForm = "TESSERA_SHIM_FORM";
constexpr std::string_view kService = "tesseraRouterBlocker";

bool is_blocker_call(const Expr& expr, const std::string& local) {
    return expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
           expr.operands[0]->kind == ExprKind::Identifier && expr.operands[0]->text == local;
}

bool is_member_of(const Expr& expr, const std::string& object) {
    return expr.kind == ExprKind::Member && expr.operands.size() == 1 && expr.operands[0] &&
           expr.operands[0]->kind == ExprKind::Identifier && expr.operands[0]->text == object;
}

// Rewrites the uses of the `blocker` binding inside one component.
struct Uses {
    const std::string& blocker;
    const std::string& state_name;
    DiagnosticSink& sink;
    bool state_read = false;
    bool misused = false;

    bool operator()(JsxNode&) const {
        return true;
    }

    bool operator()(Expr& expr) {
        if (expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
            is_member_of(*expr.operands[0], blocker)) {
            Expr& callee = *expr.operands[0];
            const bool proceed = callee.text == "proceed";
            const bool reset = callee.text == "reset";
            if ((proceed || reset) && expr.operands.size() == 1) {
                callee.operands[0]->text = std::string(kService);
                callee.text = proceed ? "proceed" : "reset_block";
                return false;
            }
        }
        if (is_member_of(expr, blocker) && expr.text == "state") {
            expr.kind = ExprKind::Identifier;
            expr.text = state_name;
            expr.operands.clear();
            expr.height = 1;
            state_read = true;
            return false;
        }
        if (expr.kind == ExprKind::Identifier && expr.text == blocker) {
            sink.error(kForm, "the `useBlocker` result is used in a form outside the shim",
                       expr.span,
                       "read blocker.state === \"blocked\" and call blocker.proceed() or "
                       "blocker.reset(); the object itself and blocker.location have no form");
            misused = true;
        }
        return true;
    }
};

void rewrite_component(ModuleItem& item, DiagnosticSink& sink, const std::string& local) {
    for (std::size_t index = 0; index < item.body.size(); ++index) {
        Statement& statement = item.body[index];
        if (!statement.init || !is_blocker_call(*statement.init, local)) {
            continue;
        }
        const Expr& call = *statement.init;
        const Span span = statement.span;
        const bool plain = statement.kind == StatementKind::Const && !statement.array_pattern &&
                           statement.object_pattern.empty() && statement.names.size() == 1 &&
                           call.operands.size() == 2 && call.type_args.empty() &&
                           call.operands[1] && call.operands[1]->kind == ExprKind::Identifier;
        if (!plain) {
            sink.error(kForm, "`useBlocker` is not written in its accepted form", span,
                       "write `const blocker = useBlocker(dirty);` with a state variable, prop "
                       "or const as the condition; compute a compound condition into a const "
                       "first. A function condition has no form");
            continue;
        }
        const std::string blocker = statement.names.front();
        const std::string when = call.operands[1]->text;
        const std::string state_name = "tesseraBlockerState_" + blocker;
        Uses uses{blocker, state_name, sink};
        // The binding itself is erased below, so only the statements after it can read it.
        for (std::size_t rest = index + 1; rest < item.body.size(); ++rest) {
            if (item.body[rest].init) {
                walk_expr(*item.body[rest].init, uses);
            }
        }
        if (item.returned) {
            walk_jsx(*item.returned, uses);
        }
        std::vector<Statement> replacement;
        replacement.push_back(make_router_service_binding(std::string(kService), span));
        if (uses.state_read) {
            replacement.push_back(
                make_observable_read(state_name, std::string(kService), "block_state", span));
        }
        std::vector<ExprPtr> block_args;
        block_args.push_back(make_identifier(when, span));
        std::vector<ExprPtr> release_args;
        release_args.push_back(make_boolean(false, span));
        replacement.push_back(make_effect(
            make_method_call(std::string(kService), "block", std::move(block_args), span),
            make_method_call(std::string(kService), "block", std::move(release_args), span), {when},
            span));
        item.body.erase(item.body.begin() + static_cast<std::ptrdiff_t>(index));
        item.body.insert(item.body.begin() + static_cast<std::ptrdiff_t>(index),
                         std::make_move_iterator(replacement.begin()),
                         std::make_move_iterator(replacement.end()));
        index += replacement.size() - 1;
    }
}

} // namespace

void rewrite_blocker(Module& module, DiagnosticSink& sink, const std::string& local) {
    if (local.empty()) {
        return;
    }
    for (ModuleItem& item : module.items) {
        if (item.kind == ItemKind::Component) {
            rewrite_component(item, sink, local);
        } else if (item.kind == ItemKind::Hook) {
            for (const Statement& statement : item.body) {
                if (statement.init && is_blocker_call(*statement.init, local)) {
                    sink.error(kForm, "`useBlocker` is not accepted inside a custom hook",
                               statement.span,
                               "call `useBlocker` in the component and pass the state to the hook");
                }
            }
        }
    }
}

} // namespace tessera::compiler::jsx::shim
