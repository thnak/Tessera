// SPDX-License-Identifier: MIT

// `TESSERA_JSX_ASYNC_UNCONSUMED` (ADR-124 decision 13, issue #1571 slice 0). A network request has
// to be explicit: a `fetch(...)` is only meaningful as the receiver of a
// `.then`/`.catch`/`.finally` chain or as the operand of an `await`
// (docs/specs/jsx-subset-v1-jsx.md section 12.2, ADR-075). A call whose result is never consumed (a
// bare statement, an argument, a JSX child, a local nothing chains or awaits) is a fire-and-forget
// request, the detached task the runtime forbids, and the lowering would drop it without a trace.
// This is the check the genui sandbox used to run on its own (it now reads this diagnostic).
//
// The same pass rejects `Promise.resolve`/`Promise.reject` (decision 2): both create a promise
// with no owner, just like a detached request.

#include "arrows_effects.hpp"
#include "expr_walk.hpp"
#include "reporter.hpp"

#include <set>
#include <string>
#include <string_view>

namespace tessera::compiler::rules {

using jsx::Expr;
using jsx::ExprKind;

namespace {

constexpr std::string_view kUnconsumed = "TESSERA_JSX_ASYNC_UNCONSUMED";

bool is_network_call(const Expr& expr) {
    return expr.kind == ExprKind::Call && !expr.operands.empty() &&
           expr.operands[0]->kind == ExprKind::Identifier && expr.operands[0]->text == "fetch";
}

bool is_chain_method(std::string_view name) {
    return name == "then" || name == "catch" || name == "finally";
}

// `x.then(...)`, `x.catch(...)`, `x.finally(...)`: the receiver, or null.
const Expr* chain_receiver(const Expr& expr) {
    if (expr.kind != ExprKind::Call || expr.operands.empty()) {
        return nullptr;
    }
    const Expr& callee = *expr.operands[0];
    if (callee.kind != ExprKind::Member || !is_chain_method(callee.text) ||
        callee.operands.empty()) {
        return nullptr;
    }
    return callee.operands[0].get();
}

bool is_await(const Expr& expr) {
    return expr.kind == ExprKind::Unary && expr.text == "await" && !expr.operands.empty();
}

template<typename F> void each_child_expr(const Expr& expr, F&& fn) {
    for (const jsx::ExprPtr& operand : expr.operands) {
        if (operand) {
            fn(*operand);
        }
    }
    for (const jsx::ObjectProperty& property : expr.properties) {
        if (property.value) {
            fn(*property.value);
        }
    }
    if (expr.spread_base) {
        fn(*expr.spread_base);
    }
    for (const auto& part : expr.spread_parts) {
        if (part) {
            fn(*part);
        }
    }
    if (expr.jsx) {
        const auto each_jsx = [&](const auto& self, const jsx::JsxNode& node) -> void {
            for (const jsx::JsxAttribute& attribute : node.attributes) {
                if (attribute.expr) {
                    fn(*attribute.expr);
                }
            }
            if (node.expr) {
                fn(*node.expr);
            }
            for (const jsx::JsxPtr& child : node.children) {
                if (child) {
                    self(self, *child);
                }
            }
        };
        each_jsx(each_jsx, *expr.jsx);
    }
}

class Scan {
public:
    explicit Scan(Context& ctx)
        : ctx_(ctx) {}

    void run() {
        const jsx::ModuleItem& item = ctx_.item;
        if (item.init) {
            collect(*item.init);
        }
        for (const jsx::Statement& statement : item.body) {
            if (statement.init) {
                collect(*statement.init);
            }
        }
        for_each_root_jsx(item, [&](const Expr& e) { collect(e); });
        if (item.init) {
            check(*item.init, false, {});
        }
        for (const jsx::Statement& statement : item.body) {
            if (!statement.init) {
                continue;
            }
            const bool single_const = statement.kind == jsx::StatementKind::Const &&
                                      !statement.array_pattern && statement.names.size() == 1;
            const bool read = single_const && consumed_names_.contains(statement.names[0]);
            check(*statement.init, read,
                  single_const ? std::string_view(statement.names[0]) : std::string_view{});
        }
        for_each_root_jsx(item, [&](const Expr& e) { check(e, false, {}); });
    }

private:
    template<typename F> void for_each_root_jsx(const jsx::ModuleItem& item, F&& fn) {
        const auto each_jsx = [&](const auto& self, const jsx::JsxNode& node) -> void {
            for (const jsx::JsxAttribute& attribute : node.attributes) {
                if (attribute.expr) {
                    fn(*attribute.expr);
                }
            }
            if (node.expr) {
                fn(*node.expr);
            }
            for (const jsx::JsxPtr& child : node.children) {
                if (child) {
                    self(self, *child);
                }
            }
        };
        if (item.returned) {
            each_jsx(each_jsx, *item.returned);
        }
    }

    // Names a chain reads or an `await` consumes: a local bound to a network call is consumed when
    // one of these names it.
    void collect(const Expr& expr) {
        if (const Expr* receiver = chain_receiver(expr);
            receiver != nullptr && receiver->kind == ExprKind::Identifier) {
            consumed_names_.insert(receiver->text);
        }
        if (is_await(expr) && expr.operands[0]->kind == ExprKind::Identifier) {
            consumed_names_.insert(expr.operands[0]->text);
        }
        each_child_expr(expr, [&](const Expr& child) { collect(child); });
    }

    void report(const Expr& call, std::string_view bound) {
        std::string message = "a `fetch(...)` result that is never consumed";
        if (!bound.empty()) {
            message += " (bound to `" + std::string(bound) + "`, which nothing chains or awaits)";
        }
        message += ": a network request must be explicit";
        ctx_.error(kUnconsumed, std::move(message), call.span,
                   "chain `.then(...).catch(...)` on it, or `await` it in a `useAsyncEffect`; "
                   "fire-and-forget is not supported");
    }

    void check(const Expr& expr, bool consumed, std::string_view bound) {
        if (is_network_call(expr) && !consumed) {
            report(expr, bound);
            return;
        }
        if (const Expr* receiver = chain_receiver(expr)) {
            check(*receiver, true, {});
            for (std::size_t i = 1; i < expr.operands.size(); ++i) {
                check(*expr.operands[i], false, {});
            }
            return;
        }
        if (is_await(expr)) {
            check(*expr.operands[0], true, {});
            return;
        }
        if (expr.kind == ExprKind::Const && expr.operands.size() == 1) {
            check(*expr.operands[0], consumed_names_.contains(expr.text), expr.text);
            return;
        }
        each_child_expr(expr, [&](const Expr& child) { check(child, false, {}); });
    }

    Context& ctx_;
    std::set<std::string, std::less<>> consumed_names_;
};

} // namespace

void check_network_consumed(Context& ctx) {
    Scan(ctx).run();
}

} // namespace tessera::compiler::rules

namespace tessera::compiler::rules {
namespace {

using jsx::Expr;
using jsx::ExprKind;

bool is_promise_static_call(const Expr& expr) {
    if (expr.kind != ExprKind::Call || expr.operands.empty() || !expr.operands[0]) {
        return false;
    }
    const Expr& callee = *expr.operands[0];
    return callee.kind == ExprKind::Member && callee.operands.size() == 1 && callee.operands[0] &&
           callee.operands[0]->kind == ExprKind::Identifier &&
           callee.operands[0]->text == "Promise" &&
           (callee.text == "resolve" || callee.text == "reject");
}

void scan_promise_statics(Context& ctx, const Expr& expr) {
    if (is_promise_static_call(expr)) {
        ctx.error("TESSERA_JSX_SUBSET_ASYNC",
                  "`Promise." + expr.operands[0]->text +
                      "` creates a promise with no owner; a chain starts at an async service call",
                  expr.span,
                  "return a `Task<T>` from a `bind::` method, or call an async service method and "
                  "`await` it");
        return;
    }
    if (arrow_detail::chain_statement(expr)) {
        // The base of a chain is the chain checker's to report (`TESSERA_JSX_SUBSET_ASYNC` at the
        // chain); scanning the callbacks still finds a `Promise.resolve` inside one.
        for (std::size_t i = 1; i < expr.operands.size(); ++i) {
            if (expr.operands[i]) {
                scan_promise_statics(ctx, *expr.operands[i]);
            }
        }
        return;
    }
    auto visit = [&](const Expr& child) { scan_promise_statics(ctx, child); };
    for_each_child(expr, visit);
}

} // namespace

void check_async_rejected(Context& ctx) {
    if (ctx.item.init) {
        scan_promise_statics(ctx, *ctx.item.init);
    }
    for (const jsx::Statement& statement : ctx.item.body) {
        if (statement.init) {
            scan_promise_statics(ctx, *statement.init);
        }
    }
    if (ctx.item.returned) {
        auto visit = [&](const Expr& child) { scan_promise_statics(ctx, child); };
        for_each_jsx_expr(*ctx.item.returned, visit);
    }
}

} // namespace tessera::compiler::rules
