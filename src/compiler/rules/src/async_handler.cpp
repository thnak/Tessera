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
#include "async_join.hpp"
#include "async_steps.hpp"
#include "async_task.hpp"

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

constexpr std::string_view kChain = "TESSERA_JSX_ASYNC_CHAIN";
constexpr std::string_view kDepth = "TESSERA_JSX_ASYNC_DEPTH";
constexpr std::string_view kType = "TESSERA_JSX_ASYNC_TYPE";
constexpr std::string_view kUnhandled = "TESSERA_JSX_ASYNC_UNHANDLED";
constexpr std::string_view kSubset = "TESSERA_JSX_SUBSET_ASYNC";
constexpr std::string_view kServiceAsync = "TESSERA_REACT_SERVICE_ASYNC";

bool chain_method(std::string_view name) {
    return name == "then" || name == "catch" || name == "finally";
}

const Expr* receiver_of(const Expr& expr) {
    if (expr.kind != ExprKind::Call || expr.operands.size() < 1 || !expr.operands[0] ||
        expr.operands[0]->kind != ExprKind::Member || !chain_method(expr.operands[0]->text) ||
        expr.operands[0]->operands.empty()) {
        return nullptr;
    }
    return expr.operands[0]->operands[0].get();
}

struct Chain {
    const Expr* base = nullptr;
    std::vector<const Expr*> links; // the `.then(...)` etc. calls, in source order
};

Chain split_chain(const Expr& expr) {
    Chain chain;
    const Expr* current = &expr;
    while (const Expr* receiver = receiver_of(*current)) {
        chain.links.push_back(current);
        current = receiver;
    }
    chain.base = current;
    std::reverse(chain.links.begin(), chain.links.end());
    return chain;
}

// The manifest method of `svc.method(...)` when it names a service binding, else null.
const services::ManifestMethod* service_method(const Context& ctx, const Expr& call) {
    if (!is_service_call(ctx, call)) {
        return nullptr;
    }
    const Expr& callee = *call.operands[0];
    const Symbol* symbol = ctx.out.find(callee.operands[0]->text);
    if (symbol == nullptr) {
        return nullptr;
    }
    for (const ServiceUseInfo& use : ctx.out.service_uses) {
        if (use.name == symbol->name && use.decl != nullptr) {
            return use.decl->find_method(callee.text);
        }
    }
    return nullptr;
}

bool is_void(const std::string& type) {
    return type.empty() || type == "void";
}

// The statements of a link's arrow: a block's list, or the one concise expression.
bool statements_are_handler(const Context& ctx, const Expr& arrow) {
    return !arrow.operands.empty() &&
           std::all_of(arrow.operands.begin(), arrow.operands.end(),
                       [&](const jsx::ExprPtr& s) { return s && handler_statement(ctx, *s); });
}

// What one chain link does with the value it receives: nothing (setter calls), or it starts the
// next async call whose result the following `.then` receives.
struct LinkResult {
    bool ok = true;
    std::string returns = "void";
};

class ChainChecker {
public:
    ChainChecker(Context& ctx, const Expr& statement, bool in_try_catch)
        : ctx_(ctx),
          statement_(statement),
          in_try_catch_(in_try_catch) {}

    // Reports every problem it finds; the step count is returned for the handler's bound.
    std::size_t run() {
        const Chain chain = split_chain(statement_);
        std::string value;
        bool can_fail =
            true; // a failing step needs an error route (an allSettled join cannot fail)
        const bool join = chain.base != nullptr && is_join_call(*chain.base);
        const services::ManifestMethod* method =
            chain.base != nullptr && !join ? service_method(ctx_, *chain.base) : nullptr;
        if (join) {
            // ADR-124 slice 6: `Promise.all([...]).then(([a, b]) => ...)`. The join is the first
            // step; a tuple resolves to the children's values, destructured by the first `.then`.
            const JoinShape shape = check_join(ctx_, *chain.base, true);
            if (!shape.ok) {
                return 0;
            }
            value = shape.tuple ? "tuple" : shape.race_type;
            tuple_arity_ = shape.tuple ? shape.children : 0;
            can_fail = shape.can_fail;
        } else if (method == nullptr) {
            ctx_.error(kSubset,
                       "`.then`, `.catch` and `.finally` are only supported on a call of an async "
                       "method of a `useService` service",
                       statement_.span,
                       "chain on `svc.method(...)`, or write an async handler with `await`");
            return 0;
        }
        if (!join && !method->async) {
            ctx_.error(kServiceAsync,
                       "`" + method->name +
                           "` is not declared `async` in the manifest, so it cannot start a chain",
                       statement_.span, "remove the chain, or mark the method `\"async\": true`");
            return 0;
        }
        if (!join) {
            value = method->returns;
        }
        std::size_t steps = 1;
        bool seen_catch = false;
        bool seen_finally = false;
        for (const Expr* link : chain.links) {
            const std::string& name = link->operands[0]->text;
            if (seen_finally) {
                ctx_.error(kChain, "`.finally` must be the last link of a chain", link->span,
                           "move the `.finally(...)` to the end");
                return steps;
            }
            if (link->operands.size() != 2 || !link->operands[1]) {
                ctx_.error(kChain,
                           "`." + name + "` takes exactly one callback" +
                               (name == "then" ? ": the two-argument `.then(ok, fail)` is not "
                                                 "supported"
                                               : std::string()),
                           link->span,
                           name == "then" ? "route the error with `.catch(e => ...)`" : "");
                return steps;
            }
            const Expr& argument = *link->operands[1];
            if (name == "then") {
                if (seen_catch) {
                    ctx_.error(kChain,
                               "a `.then` after `.catch` is not supported: the chain ends with its "
                               "error route",
                               link->span, "put the `.then` steps before the `.catch`");
                    return steps;
                }
                ++steps;
                const LinkResult result = then_link(argument, value, steps);
                if (!result.ok) {
                    return steps;
                }
                value = result.returns;
            } else if (name == "catch") {
                if (seen_catch) {
                    ctx_.error(kChain, "a chain has one `.catch`", link->span,
                               "merge the error handling into one `.catch(e => ...)`");
                    return steps;
                }
                seen_catch = true;
                end_link(argument, "catch", 1, link->span);
            } else {
                seen_finally = true;
                end_link(argument, "finally", 0, link->span);
            }
        }
        if (can_fail && !seen_catch && !in_try_catch_) {
            report_unhandled(statement_.span);
        }
        if (steps > kMaxAsyncSteps) {
            report_depth(steps, statement_.span);
        }
        return steps;
    }

private:
    // A `.then` callback: an arrow whose body is setter calls or the one async call the next
    // `.then` receives. Anything else has no type the next step could read.
    LinkResult then_link(const Expr& argument, const std::string& value, std::size_t& steps) {
        LinkResult result;
        const bool array_param = !argument.array_pattern.empty();
        if (argument.kind != ExprKind::Arrow || (argument.params.size() > 1 && !array_param) ||
            argument.is_async) {
            fail_link(argument.span,
                      "a `.then` callback is an arrow with at most one parameter (not async)");
            result.ok = false;
            return result;
        }
        // The first `.then` after a `Promise.all`/`allSettled` receives its tuple, destructured.
        const std::size_t arity = std::exchange(tuple_arity_, 0);
        if (array_param != (arity > 0 && !argument.params.empty()) ||
            (array_param && argument.array_pattern.size() != arity)) {
            ctx_.error(kType,
                       arity > 0
                           ? "a `Promise` join of " + std::to_string(arity) +
                                 " calls resolves to a tuple: destructure it as `([a, b]) => ...`"
                           : "an array pattern parameter is only for the tuple of a `Promise.all` "
                             "or `Promise.allSettled`",
                       argument.span, "name every member: one name per call");
            result.ok = false;
            return result;
        }
        if (!argument.params.empty() && is_void(value)) {
            ctx_.error(kType,
                       "`" + argument.params[0] +
                           "` has no type: the previous step returns no value",
                       argument.span, "write `.then(() => ...)`");
            result.ok = false;
            return result;
        }
        // ADR-124 decision 2: the step parameter has the previous step's declared type; `?.` on a
        // non-optional one warns (it is never an error, so the chain still lowers).
        if (!array_param && !argument.params.empty()) {
            warn_optional_on_step(ctx_, argument, argument.params[0], value);
        }
        if (!argument.arrow_block_body && argument.operands.size() == 1 && argument.operands[0]) {
            const services::ManifestMethod* next = service_method(ctx_, *argument.operands[0]);
            if (next != nullptr && next->async) {
                ++steps;
                result.returns = next->returns;
                return result;
            }
        }
        if (!statements_are_handler(ctx_, argument)) {
            ctx_.error(kType,
                       "this `.then` step has no derivable type: its body must be setter calls or "
                       "one async service call",
                       argument.span,
                       "return the next async call (`r => svc.next(r)`) or set state in the body");
            result.ok = false;
        }
        return result;
    }

    void end_link(const Expr& argument, std::string_view name, std::size_t max_params,
                  jsx::Span span) {
        // ADR-124 decision 2, `.finally` row: an `await` or a chain inside the finalizer is
        // `TESSERA_JSX_SUBSET_ASYNC` (the finalizer is one segment of the run, not a new chain).
        if (name == "finally" && argument.kind == ExprKind::Arrow &&
            (argument.is_async || holds_chain_or_await(argument))) {
            ctx_.error(kSubset,
                       "an `await` or a chain inside a `.finally` callback is not supported: the "
                       "finalizer is one segment of the run",
                       span,
                       "move the chain before the `.finally`, and keep the finalizer to "
                       "setter and service calls");
            return;
        }
        if (argument.kind != ExprKind::Arrow || argument.params.size() > max_params ||
            argument.is_async || !statements_are_handler(ctx_, argument)) {
            ctx_.error(kChain,
                       "`." + std::string(name) + "` takes an arrow of setter and service calls" +
                           (max_params == 0 ? " with no parameter" : " with at most one parameter"),
                       span);
        }
    }

    void fail_link(jsx::Span span, std::string message) {
        ctx_.error(kChain, std::move(message), span);
    }

    void report_unhandled(jsx::Span span) {
        report_error_route(ctx_, span);
    }

    void report_depth(std::size_t steps, jsx::Span span) {
        ctx_.error(kDepth,
                   "a chain has " + std::to_string(steps) + " steps; the limit is " +
                       std::to_string(kMaxAsyncSteps),
                   span, "move the logic into a `bind::` method");
    }

    Context& ctx_;
    const Expr& statement_;
    bool in_try_catch_;
    std::size_t tuple_arity_ = 0;
};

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
            (void)ChainChecker(ctx_, statement, in_try_catch).run();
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
        if (is_awaited_service_call(ctx_, statement) || is_bound_await(ctx_, statement)) {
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
    return expr.kind == ExprKind::Call && receiver_of(expr) != nullptr;
}

bool is_async_handler_statement(const Context& ctx, const Expr& statement) {
    return handler_statement(ctx, statement) || chain_statement(statement) ||
           is_join_statement(statement) || is_await_sleep(ctx, statement) ||
           is_awaited_service_call(ctx, statement) || is_bound_await(ctx, statement) ||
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
    if (!arrow.params.empty()) {
        ctx.error(kSubset,
                  "an async handler takes no parameters in V1: read the value from state or a prop",
                  arrow.span, "write `async () => { ... }`");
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
