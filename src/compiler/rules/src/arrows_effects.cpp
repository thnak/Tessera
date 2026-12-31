// SPDX-License-Identifier: MIT

// The statement forms of an inline effect body: timer calls, `await`, awaited service calls and
// `try` (ADR-104, issue #1524). Split from arrows.cpp, which reached the 500-line limit.

#include "arrows_effects.hpp"
#include "async_chain.hpp"
#include "async_join.hpp"
#include "async_task.hpp"
#include "expr_walk.hpp"
#include "fetch_chain.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::compiler::rules::arrow_detail {

using jsx::Expr;
using jsx::ExprKind;

static bool is_try_body_statement(const Context& ctx, const Expr& statement, bool allow_await);

// ADR-104 follow-up 4 (issue #1526): the optional `{ keepAlive: true }` argument of a timer call.
// One boolean literal property, no spread; the same shape lowering reads.
enum class TimerOptionShape : std::uint8_t { Absent, Valid, Invalid };

TimerOptionShape timer_option_shape(const Expr* options) {
    if (options == nullptr) {
        return TimerOptionShape::Absent;
    }
    if (options->kind != ExprKind::Object || options->spread_base != nullptr ||
        !options->computed_keys.empty() || options->properties.size() != 1) {
        return TimerOptionShape::Invalid;
    }
    const jsx::ObjectProperty& property = options->properties.front();
    if (property.key != "keepAlive" || !property.value ||
        property.value->kind != ExprKind::Boolean) {
        return TimerOptionShape::Invalid;
    }
    return TimerOptionShape::Valid;
}

// ADR-104: the timer calls an effect body may hold. The callee must be the global (a component
// symbol of the same name shadows it), so a user's own `setTimeout` handler is never mistaken.
static bool is_global_call(const Context& ctx, const Expr& expr, std::string_view first,
                           std::string_view second) {
    if (expr.kind != ExprKind::Call || expr.operands.empty() || !expr.operands[0] ||
        expr.operands[0]->kind != ExprKind::Identifier) {
        return false;
    }
    const std::string& name = expr.operands[0]->text;
    return (name == first || name == second) && ctx.out.find(name) == nullptr;
}

// The callback of a timer: a parameterless arrow of setter calls only, or a declared inline
// handler. A native (`bind::`) handler is not accepted: the base has no thunk to the developer.
static bool is_timer_callback(const Context& ctx, const Expr& callback) {
    if (callback.kind == ExprKind::Arrow) {
        return callback.params.empty() && setter_only(ctx, callback);
    }
    if (callback.kind != ExprKind::Identifier) {
        return false;
    }
    const Symbol* symbol = ctx.out.find(callback.text);
    if (symbol == nullptr || symbol->kind != SymbolKind::Handler ||
        symbol->statement == kNoStatement) {
        return false;
    }
    const jsx::Statement& declaration = ctx.item.body[symbol->statement];
    const ArrowInfo* info = declaration.init ? ctx.out.find_arrow(declaration.init.get()) : nullptr;
    return info != nullptr && info->role == ArrowRole::InlineHandler &&
           declaration.init->params.empty();
}

bool is_latest_timer_call(const Context& ctx, const Expr& expr) {
    return is_global_call(ctx, expr, "tesseraTimeout", "tesseraInterval");
}

// `setTimeout(cb, ms[, { keepAlive: true }])` / `setInterval(cb, ms[, { keepAlive: true }])`, or
// the form of either that `useTimeout` / `useInterval` rewrite to.
bool is_timer_start_call(const Context& ctx, const Expr& expr) {
    if ((!is_global_call(ctx, expr, "setTimeout", "setInterval") &&
         !is_latest_timer_call(ctx, expr)) ||
        (expr.operands.size() != 3 && expr.operands.size() != 4) || !expr.operands[1] ||
        !expr.operands[2] || !is_timer_callback(ctx, *expr.operands[1])) {
        return false;
    }
    return expr.operands.size() == 3 ||
           timer_option_shape(expr.operands[3].get()) == TimerOptionShape::Valid;
}

const Expr* find_timer_call(const Context& ctx, const Expr& expr) {
    // The callee name test is deliberately looser than `is_timer_start_call`: a malformed timer in
    // a handler is still a timer in a handler, and the handler rejection names the sanctioned
    // spelling rather than the argument shape.
    if (is_global_call(ctx, expr, "setTimeout", "setInterval")) {
        return &expr;
    }
    const Expr* found = nullptr;
    auto visit = [&](const Expr& child) {
        if (found == nullptr) {
            found = find_timer_call(ctx, child);
        }
    };
    for_each_child(expr, visit);
    return found;
}

// `clearTimeout(t)` / `clearInterval(t)` on a handle an earlier statement of the same effect
// stored. The handle is never a value: it only names the call site.
bool is_timer_clear_call(const Context& ctx, const Expr& expr,
                         const std::vector<std::string>& handles) {
    return is_global_call(ctx, expr, "clearTimeout", "clearInterval") &&
           expr.operands.size() == 2 && expr.operands[1] &&
           expr.operands[1]->kind == ExprKind::Identifier &&
           std::find(handles.begin(), handles.end(), expr.operands[1]->text) != handles.end();
}

// Issue #1611: `tesseraClock(setter, ms[, { keepAlive: true }])`, the statement `useNow` rewrites
// to (shim_timers.cpp). The first argument names a state setter, which the clock writes; `ms` is
// the tick period.
bool is_clock_call(const Context& ctx, const Expr& expr) {
    if (!is_global_call(ctx, expr, "tesseraClock", "tesseraClock") ||
        (expr.operands.size() != 3 && expr.operands.size() != 4) || !expr.operands[1] ||
        !expr.operands[2] || expr.operands[1]->kind != ExprKind::Identifier) {
        return false;
    }
    if (expr.operands.size() == 4 &&
        timer_option_shape(expr.operands[3].get()) != TimerOptionShape::Valid) {
        return false;
    }
    const Symbol* setter = ctx.out.find(expr.operands[1]->text);
    return setter != nullptr && setter->kind == SymbolKind::StateSetter;
}

// Reports a malformed timer option with a named diagnostic instead of letting the effect fall out
// of the inline body shape and ask for a `bind::` annotation.
void check_timer_options(Context& ctx, const Expr& arrow) {
    const auto check = [&](const Expr& expr) {
        if (expr.kind != ExprKind::Call || expr.operands.empty() || !expr.operands[0] ||
            expr.operands[0]->kind != ExprKind::Identifier) {
            return;
        }
        const std::string& name = expr.operands[0]->text;
        if ((name != "setTimeout" && name != "setInterval" && name != "tesseraClock") ||
            ctx.out.find(name) != nullptr) {
            return;
        }
        const bool too_many = expr.operands.size() > 4;
        const bool bad = expr.operands.size() == 4 &&
                         timer_option_shape(expr.operands[3].get()) != TimerOptionShape::Valid;
        if (too_many || bad) {
            ctx.error(
                "TESSERA_IR_UNSUPPORTED", "the options of `" + name + "` are `{ keepAlive: true }`",
                expr.operands.size() > 3 && expr.operands[3] ? expr.operands[3]->span : expr.span,
                "write `{ keepAlive: true }` or omit the option");
        }
    };
    for (const jsx::ExprPtr& statement : arrow.operands) {
        if (!statement) {
            continue;
        }
        if (statement->kind == ExprKind::Const && statement->operands.size() == 1 &&
            statement->operands[0]) {
            check(*statement->operands[0]);
        } else {
            check(*statement);
        }
    }
}

// ADR-104 decision 2: `await sleep(ms)`, the step boundary of an async effect. `sleep` is the
// global (shadowed by a component symbol of the same name); `await` parses in `useAsyncEffect`.
bool is_await_sleep(const Context& ctx, const Expr& expr) {
    if (expr.kind != ExprKind::Unary || expr.text != "await" || expr.operands.size() != 1 ||
        !expr.operands[0]) {
        return false;
    }
    const Expr& call = *expr.operands[0];
    return is_global_call(ctx, call, "sleep", "sleep") && call.operands.size() == 2 &&
           call.operands[1] != nullptr;
}

// Issue #1524: `await svc.method(args)`; that the method is `async` is service.cpp's rule. ADR-124:
// `await fetch(url).then(r => r.json<T>())` is the same kind of step (fetch_chain.cpp).
bool is_awaited_call(const Context& ctx, const Expr& expr) {
    return expr.kind == ExprKind::Unary && expr.text == "await" && expr.operands.size() == 1 &&
           expr.operands[0] &&
           (is_service_call(ctx, *expr.operands[0]) || is_fetch_read(ctx, *expr.operands[0]));
}

// A statement of an async effect's try, catch or finally body: a handler statement, an awaited call
// (also `const r = await ...`), `await sleep(ms)` or a nested `try`; no `await` in catch/finally.
static bool is_try_body_statement(const Context& ctx, const Expr& statement, bool allow_await);

static bool is_try_block(const Context& ctx, const Expr& block, bool allow_await) {
    return block.kind == ExprKind::Block &&
           std::all_of(block.operands.begin(), block.operands.end(), [&](const jsx::ExprPtr& s) {
               return s && is_try_body_statement(ctx, *s, allow_await);
           });
}

bool is_try_statement(const Context& ctx, const Expr& statement) {
    // The parser always writes three non-null blocks.
    return statement.kind == ExprKind::Try && statement.operands.size() == 3 &&
           is_try_block(ctx, *statement.operands[0], true) &&
           is_try_block(ctx, *statement.operands[1], false) &&
           is_try_block(ctx, *statement.operands[2], false);
}

static bool is_try_body_statement(const Context& ctx, const Expr& statement, bool allow_await) {
    const bool bound = statement.kind == ExprKind::Const && statement.operands.size() == 1 &&
                       statement.operands[0] &&
                       (is_awaited_call(ctx, *statement.operands[0]) ||
                        is_awaited_identifier_statement(statement));
    if (allow_await &&
        (bound || is_awaited_call(ctx, statement) || is_awaited_identifier_statement(statement) ||
         is_task_binding_statement(ctx, statement) || is_await_sleep(ctx, statement) ||
         is_join_statement(statement))) {
        return true;
    }
    return is_try_statement(ctx, statement) || handler_statement(ctx, statement);
}

bool holds_jump_or_return(const Expr& statement) {
    if (statement.kind == ExprKind::BreakContinue || statement.kind == ExprKind::Return) {
        return true;
    }
    return std::any_of(
        statement.operands.begin(), statement.operands.end(),
        [](const jsx::ExprPtr& child) { return child && holds_jump_or_return(*child); });
}

void count_async_slot(Context& ctx, const Expr& arrow) {
    if (!uses_async(arrow)) {
        return;
    }
    if (++ctx.out.async_slots == kMaxAsyncSlots + 1) {
        ctx.error("TESSERA_JSX_ASYNC_DEPTH",
                  "a component has more than " + std::to_string(kMaxAsyncSlots) +
                      " async handlers or chains",
                  arrow.span, "move the logic into a `bind::` method");
    }
}

// The joins of an effect's try bodies keep the rules a handler's have (ADR-124 decision 2): the
// member calls and, for a `fetch` member, its form.
static void check_effect_joins(Context& ctx, const Expr& statement) {
    if (const Expr* join = awaited_join(statement)) {
        (void)check_join(ctx, *join, statement.kind == ExprKind::Const);
        return;
    }
    if (statement.kind == ExprKind::Try && statement.operands.size() == 3) {
        for (const jsx::ExprPtr& inner : statement.operands[0]->operands) {
            if (inner) {
                check_effect_joins(ctx, *inner);
            }
        }
    }
}

// ADR-104 decision 2: an async effect is an inline body (no native region can hold an `await`)
// with no cleanup, because the run is cancelled for it on a dependency change and on unmount.
void check_async_effect(Context& ctx, const EffectInfo& effect) {
    constexpr std::string_view kShape =
        "an async effect body is setter, dispatch, service and timer calls and `await sleep(ms)`";
    // Issue #1533: a jump or a bare early return in an async effect is named here (the step
    // splitter owns the body); it is not the cleanup form, so `TESSERA_REACT_EFFECT_RETURN`
    // would misname it. A valued return keeps that code below, as does the cleanup arrow the
    // checker already claimed (the final statement is a return by design there).
    const bool jumps =
        effect.body != nullptr &&
        std::any_of(effect.body->operands.begin(), effect.body->operands.end(),
                    [&effect](const jsx::ExprPtr& s) {
                        return s && holds_jump_or_return(*s) &&
                               !(effect.cleanup != nullptr && s->kind == ExprKind::Return &&
                                 !s->operands.empty());
                    });
    if (jumps) {
        ctx.error("TESSERA_JSX_SUBSET_ASYNC",
                  "an async effect body holds a `break`, `continue` or early `return;`: a step "
                  "boundary owns the body, so a jump cannot be placed",
                  effect.body->span, "guard the statements after the jump with `if` instead");
    } else if (!effect.bind_id.empty()) {
        ctx.error("TESSERA_JSX_SUBSET_ASYNC", "an async effect has no `bind::` region",
                  effect.body->span, std::string(kShape));
    } else if (effect.cleanup != nullptr) {
        ctx.error("TESSERA_REACT_EFFECT_RETURN",
                  "an async effect returns no cleanup: its run is cancelled for it when its "
                  "dependencies change and on unmount",
                  effect.cleanup->span, "remove the `return`");
    } else if (!effect.inline_body) {
        ctx.error("TESSERA_JSX_SUBSET_ASYNC", "this async effect body is not an inline body",
                  effect.body->span, std::string(kShape));
    } else {
        // A chain keeps the handler rules: one error route, bounded steps, typed step values.
        for (const jsx::ExprPtr& statement : effect.body->operands) {
            if (statement && chain_statement(*statement)) {
                (void)check_chain(ctx, *statement, false);
            } else if (statement) {
                check_effect_joins(ctx, *statement);
            }
        }
    }
}

// Issue #1524: `useEffect(callback, [deps], onError)` (or the `useAsyncEffect` sugar with the
// third argument) routes an uncaught error to a callback of setter, dispatch and service calls.
// The parameter is the error text (`e`/`e.message`). Only an async effect may have one.
void check_effect_on_error(Context& ctx, const EffectInfo& effect) {
    const Expr& callback = *effect.on_error;
    if (!effect.body->is_async) {
        ctx.error("TESSERA_REACT_HOOK_ARG", "`onError` is supported only for an async effect",
                  callback.span, "remove the `onError` argument");
        return;
    }
    if (callback.kind != ExprKind::Arrow || callback.is_async || callback.params.size() > 1) {
        ctx.error("TESSERA_REACT_HOOK_ARG",
                  "the `onError` callback is an arrow with no parameter or one `(e)` error "
                  "parameter",
                  callback.span, "write `(e) => { setError(e.message); }`");
        return;
    }
    const bool body_ok = std::all_of(callback.operands.begin(), callback.operands.end(),
                                     [&](const jsx::ExprPtr& statement) {
                                         return statement && handler_statement(ctx, *statement);
                                     });
    if (!body_ok) {
        ctx.error("TESSERA_REACT_HOOK_ARG",
                  "the `onError` callback is made of setter, dispatch and service calls only",
                  callback.span, "write `(e) => { setError(e.message); }`");
    }
}

} // namespace tessera::compiler::rules::arrow_detail
