// SPDX-License-Identifier: MIT

#include "shim_ast_build.hpp"
#include "shim_blocker.hpp"
#include "shim_walk.hpp"

#include <algorithm>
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

// True when `expr` reads one of `names` (the parameters of a function condition).
struct Mentions {
    const std::vector<std::string>& names;
    bool found = false;

    bool operator()(JsxNode&) const {
        return true;
    }

    bool operator()(Expr& expr) {
        if (expr.kind == ExprKind::Identifier &&
            std::ranges::find(names, expr.text) != names.end()) {
            found = true;
        }
        return !found;
    }
};

// The names a condition reads, in first-use order: the dependencies of the guard effect.
struct NameCollector {
    std::vector<std::string>& names;

    bool operator()(JsxNode&) const {
        return true;
    }

    bool operator()(Expr& expr) {
        if (expr.kind == ExprKind::Identifier &&
            std::ranges::find(names, expr.text) == names.end()) {
            names.push_back(expr.text);
        }
        return true;
    }
};

// The condition expression of `useBlocker(arg)`: any expression, or a function condition whose
// parameters (the locations react-router passes) the body does not read. Null with a diagnostic
// when the argument has no form.
ExprPtr condition_of(ExprPtr& argument, DiagnosticSink& sink, const Span& span) {
    if (argument->kind != ExprKind::Arrow) {
        return std::move(argument);
    }
    Expr& arrow = *argument;
    if (arrow.arrow_block_body || arrow.operands.size() != 1 || !arrow.operands[0] ||
        arrow.is_async) {
        sink.error(kForm, "a `useBlocker` function condition is one expression", span,
                   "write `useBlocker(() => dirty)` or `useBlocker(dirty)`");
        return nullptr;
    }
    std::vector<std::string> names = arrow.params;
    for (const ParamBinding& binding : arrow.param_pattern) {
        names.push_back(binding.local);
    }
    Mentions mentions{names};
    walk_expr(*arrow.operands[0], mentions);
    if (mentions.found) {
        sink.error(kForm, "a `useBlocker` function condition reads the locations", span,
                   "the compared locations have no form; hold the navigation on the state alone "
                   "(`useBlocker(dirty)`)");
        return nullptr;
    }
    return std::move(arrow.operands[0]);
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
                           call.operands.size() == 2 && call.type_args.empty() && call.operands[1];
        if (!plain) {
            sink.error(kForm, "`useBlocker` is not written in its accepted form", span,
                       "write `const blocker = useBlocker(dirty);` with the condition as the one "
                       "argument: any expression, or a function that does not read its locations");
            continue;
        }
        const std::string blocker = statement.names.front();
        ExprPtr condition = condition_of(statement.init->operands[1], sink, span);
        if (!condition) {
            continue;
        }
        // The effect depends on every name the condition reads (the cleanup cannot read the
        // previous render's value, so the effect sets and clears a hold of its own, keyed by this
        // blocker).
        std::vector<std::string> deps;
        {
            NameCollector collector{deps};
            walk_expr(*condition, collector);
        }
        const std::string key = item.name + "." + blocker;
        std::vector<Statement> replacement;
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
        replacement.push_back(make_router_service_binding(std::string(kService), span));
        if (uses.state_read) {
            replacement.push_back(
                make_observable_read(state_name, std::string(kService), "block_state", span));
        }
        const auto hold = [&](ExprPtr when_expr) {
            std::vector<ExprPtr> args;
            args.push_back(make_string(key, span));
            args.push_back(std::move(when_expr));
            return make_method_call(std::string(kService), "set_block", std::move(args), span);
        };
        replacement.push_back(
            make_effect(hold(std::move(condition)), hold(make_boolean(false, span)), deps, span));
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