// SPDX-License-Identifier: MIT

// The shape, bounds and step types of one promise chain (ADR-124): `svc.m(a).then(...).catch(...)`.
// Used for a chain in a handler and in a `useAsyncEffect` body; split from async_handler.cpp.

#include "arrows_effects.hpp"
#include "async_chain.hpp"
#include "async_join.hpp"
#include "async_steps.hpp"
#include "fetch_chain.hpp"

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::rules::arrow_detail {

using jsx::Expr;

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

namespace {

using jsx::Expr;
using jsx::ExprKind;

constexpr std::string_view kChain = "TESSERA_JSX_ASYNC_CHAIN";
constexpr std::string_view kType = "TESSERA_JSX_ASYNC_TYPE";
constexpr std::string_view kSubset = "TESSERA_JSX_SUBSET_ASYNC";
constexpr std::string_view kServiceAsync = "TESSERA_REACT_SERVICE_ASYNC";
constexpr std::string_view kDepth = "TESSERA_JSX_ASYNC_DEPTH";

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
        const bool fetch = chain.base != nullptr && is_fetch_call(ctx_, *chain.base);
        const services::ManifestMethod* method =
            chain.base != nullptr && !join && !fetch ? service_method(ctx_, *chain.base) : nullptr;
        // Links the start consumes: a `fetch` chain's body read is part of its first step.
        std::size_t first_link = 0;
        if (fetch) {
            if (!check_fetch(ctx_, *chain.base,
                             chain.links.empty() ? nullptr : chain.links.front())) {
                return 0;
            }
            first_link = 1;
            value = "fetched"; // the written type; lowering spells it
        } else if (join) {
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
        if (!join && !fetch && !method->async) {
            ctx_.error(kServiceAsync,
                       "`" + method->name +
                           "` is not declared `async` in the manifest, so it cannot start a chain",
                       statement_.span, "remove the chain, or mark the method `\"async\": true`");
            return 0;
        }
        if (!join && !fetch) {
            value = method->returns;
        }
        std::size_t steps = 1;
        bool seen_catch = false;
        bool seen_finally = false;
        for (const Expr* link : std::span(chain.links).subspan(first_link)) {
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

} // namespace

const jsx::Expr* chain_link_receiver(const jsx::Expr& expr) {
    return receiver_of(expr);
}

std::size_t check_chain(Context& ctx, const jsx::Expr& statement, bool in_try_catch) {
    return ChainChecker(ctx, statement, in_try_catch).run();
}

} // namespace tessera::compiler::rules::arrow_detail
