// SPDX-License-Identifier: MIT

// Async handlers and promise chains in TSX (ADR-124, issue #1571 slice 1): the analysis of
//
//   const save = async () => { try { await api.save(draft); setDone(true); } catch (e) { ... } };
//   <Button onClick={() => api.load(id).then(r => setItem(r)).catch(e => setError(e))} />
//
// A chain starts at a call of an `async` manifest method of a `useService` binding and continues
// with at most one `.then` per step, one `.catch` and one trailing `.finally`; every link is a
// handler-subset arrow. The checks here are the bounds (steps, slots), the error route (a failing
// step needs a `.catch` or a `try/catch`, there is no run-time unhandled rejection), the shape of
// the chain and the step typing. Lowering reads the same shapes and turns a chain into the
// `await`/`try` actions of an async handler task (docs/design/async.md).

#include "arrows_effects.hpp"
#include "async_chain.hpp"
#include "async_join.hpp"
#include "async_steps.hpp"
#include "async_task.hpp"
#include "expr_walk.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::rules::arrow_detail {
namespace {

using jsx::Expr;
using jsx::ExprKind;

constexpr std::string_view kDepth = "TESSERA_JSX_ASYNC_DEPTH";
constexpr std::string_view kType = "TESSERA_JSX_ASYNC_TYPE";
constexpr std::string_view kUnhandled = "TESSERA_JSX_ASYNC_UNHANDLED";
constexpr std::string_view kSubset = "TESSERA_JSX_SUBSET_ASYNC";

// The first `x.preventDefault()` / `x.stopPropagation()` call anywhere in `expr`, or null.
const Expr* find_event_control(const Expr& expr) {
    if (expr.kind == ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
        expr.operands[0]->kind == ExprKind::Member &&
        (expr.operands[0]->text == "preventDefault" ||
         expr.operands[0]->text == "stopPropagation")) {
        return &expr;
    }
    const Expr* found = nullptr;
    auto visit = [&found](const Expr& child) {
        if (found == nullptr) {
            found = find_event_control(child);
        }
    };
    for_each_child(expr, visit);
    return found;
}

class AsyncBodyChecker {
public:
    AsyncBodyChecker(Context& ctx, const Expr& arrow)
        : ctx_(ctx),
          arrow_(arrow) {}

    std::size_t run() {
        check_optional_reads(ctx_, arrow_);
        for (const jsx::ExprPtr& statement : arrow_.operands) {
            if (statement) {
                visit(*statement, false);
            }
        }
        if (unhandled_ && !reported_) {
            reported_ = true;
            report_error_route(ctx_, arrow_.span);
        }
        if (steps_ > kMaxAsyncSteps) {
            ctx_.error(kDepth,
                       "an async handler has " + std::to_string(steps_) + " steps; the limit is " +
                           std::to_string(kMaxAsyncSteps),
                       arrow_.span, "move the logic into a `bind::` method");
        }
        return steps_;
    }

private:
    void visit(const Expr& statement, bool in_try_catch) {
        if (chain_statement(statement)) {
            // Each chain is bounded on its own (ADR-124 decision 6: steps in one chain).
            (void)check_chain(ctx_, statement, in_try_catch);
            return;
        }
        if (statement.kind == ExprKind::Try) {
            const bool catches = statement.boolean;
            if (statement.operands.size() == 3) {
                // ADR-124 decision 2, `try` row: a `try` with no `await` or chain inside has
                // nothing to catch (a handler does not throw); the only error would be a rethrow.
                if (!block_has_async_step(ctx_, *statement.operands[0])) {
                    ctx_.error("TESSERA_JSX_SUBSET_STATEMENT",
                               "a `try` with no `await` or chain inside has nothing to catch: a "
                               "handler does not throw",
                               statement.span, "remove the `try`, or `await` the call it guards");
                    return;
                }
                for (const jsx::ExprPtr& inner : statement.operands[0]->operands) {
                    if (inner) {
                        visit(*inner, catches);
                    }
                }
            }
            return;
        }
        if (const Expr* join = awaited_join(statement)) {
            visit_join(statement, *join, in_try_catch);
            return;
        }
        if (is_awaited_identifier_statement(statement)) {
            ++steps_;
            unhandled_ = unhandled_ || !in_try_catch;
            return;
        }
        if (is_awaited_call(ctx_, statement) || is_bound_await(ctx_, statement)) {
            ++steps_;
            unhandled_ = unhandled_ || !in_try_catch;
            if (statement.kind == ExprKind::Const) {
                const services::ManifestMethod* method =
                    service_method(ctx_, *statement.operands[0]->operands[0]);
                if (method != nullptr && is_void(method->returns)) {
                    ctx_.error(kType,
                               "`" + statement.text + "` has no type: `" + method->name +
                                   "` returns no value",
                               statement.span, "write `await " + method->name + "(...)` alone");
                }
            }
            return;
        }
        if (is_await_sleep(ctx_, statement)) {
            ++steps_;
        }
    }

    // `await Promise.all([...])`, bound or not: one step, whatever the number of children.
    void visit_join(const Expr& statement, const Expr& join, bool in_try_catch) {
        ++steps_;
        const bool bound = statement.kind == ExprKind::Const;
        const JoinShape shape = check_join(ctx_, join, bound);
        if (!shape.ok) {
            return;
        }
        unhandled_ = unhandled_ || (shape.can_fail && !in_try_catch);
        if (!bound) {
            return;
        }
        const std::size_t names = statement.array_pattern.size();
        if (shape.tuple && names != shape.children) {
            ctx_.error(kType,
                       "a `Promise." + join.operands[0]->text + "` of " +
                           std::to_string(shape.children) +
                           " calls resolves to a tuple: write `const [a, b] = await ...` with one "
                           "name per call",
                       statement.span, "destructure every member");
        } else if (!shape.tuple && names != 0) {
            ctx_.error(kType, "`Promise.race` resolves to one value, not a tuple", statement.span,
                       "write `const first = await Promise.race([...])`");
        }
    }

    Context& ctx_;
    const Expr& arrow_;
    std::size_t steps_ = 0;
    bool unhandled_ = false;
    bool reported_ = false;
};

} // namespace

void report_error_route(Context& ctx, jsx::Span span) {
    ctx.error(kUnhandled,
              "a step that can fail has no error route: there is no run-time unhandled rejection",
              span,
              "add `.catch(e => ...)` to the chain, or wrap the `await` in `try { ... } catch (e) "
              "{ ... }` (an error boundary is not an error route)");
}

bool chain_statement(const Expr& expr) {
    return chain_link_receiver(expr) != nullptr;
}

bool is_async_handler_statement(const Context& ctx, const Expr& statement) {
    return handler_statement(ctx, statement) || chain_statement(statement) ||
           is_join_statement(statement) || is_await_sleep(ctx, statement) ||
           is_awaited_call(ctx, statement) || is_bound_await(ctx, statement) ||
           is_awaited_identifier_statement(statement) ||
           is_task_binding_statement(ctx, statement) || is_try_statement(ctx, statement);
}

bool is_handler_body(const Context& ctx, const Expr& arrow) {
    if (arrow.operands.empty()) {
        return false;
    }
    return std::all_of(arrow.operands.begin(), arrow.operands.end(), [&](const jsx::ExprPtr& s) {
        return s && (arrow.is_async ? is_async_handler_statement(ctx, *s)
                                    : (handler_statement(ctx, *s) || chain_statement(*s)));
    });
}

bool uses_async(const Expr& arrow) {
    return arrow.is_async ||
           std::any_of(arrow.operands.begin(), arrow.operands.end(),
                       [](const jsx::ExprPtr& s) { return s && chain_statement(*s); });
}

void check_async_handler(Context& ctx, const Expr& arrow) {
    // ADR-124 decision 2, `setTimeout` row: a timer is owned by an effect (ADR-104 decision 1); a
    // handler or a continuation that starts one has no effect to end it. Checked before the async
    // gate so a sync handler gets the same code and the same help.
    if (const jsx::Expr* timer = find_timer_call(ctx, arrow)) {
        ctx.error(kSubset, "a timer started in a handler or continuation has no effect to end it",
                  timer->span,
                  "use `await sleep(ms)` inside a `useAsyncEffect`, or start the timer in a "
                  "`useEffect` (ADR-104)");
        return;
    }
    if (!uses_async(arrow)) {
        return;
    }
    if (!arrow.param_bindings.empty()) {
        ctx.error(kSubset, "an async handler parameter is a plain name, not a destructured pattern",
                  arrow.span, "write `async (e) => { ... }` and read `e.value`");
        return;
    }
    // The event has finished dispatching by the time the first step runs.
    if (const jsx::Expr* call = find_event_control(arrow)) {
        ctx.error(kSubset,
                  "`preventDefault()` and `stopPropagation()` have no effect in an async handler or "
                  "chain: it runs after the event was dispatched",
                  call->span, "keep them in a synchronous handler");
        return;
    }
    if (arrow.is_async && !is_handler_body(ctx, arrow)) {
        ctx.error(kSubset,
                  "this async handler body is not made of setter calls, `await`, `try` and "
                  "chains of async service calls",
                  arrow.span,
                  "an `await` in a `catch` or `finally` body, a loop or a promise helper is not "
                  "supported");
        return;
    }
    (void)AsyncBodyChecker(ctx, arrow).run();
}

} // namespace tessera::compiler::rules::arrow_detail
