// SPDX-License-Identifier: MIT

// Arrow roles (docs/specs/jsx-subset-v1.md section 9, docs/design/jsx-ir-lowering.md decision 4)
// and `return` placement in effect bodies (section 7).

#include "arrows_effects.hpp"
#include "expr_walk.hpp"
#include "reporter.hpp"

#include <algorithm>

namespace tessera::compiler::rules {
namespace {

using arrow_detail::check_async_handler;
using arrow_detail::is_await_sleep;
using arrow_detail::is_awaited_service_call;
using arrow_detail::is_clock_call;
using arrow_detail::is_handler_body;
using arrow_detail::is_timer_clear_call;
using arrow_detail::is_timer_start_call;
using arrow_detail::is_try_statement;
using arrow_detail::kMaxAsyncSlots;
using arrow_detail::uses_async;
using jsx::Expr;
using jsx::ExprKind;
using jsx::StatementKind;

void add_arrow(Context& ctx, const Expr& arrow, ArrowRole role, std::string bind_id = {}) {
    if (ctx.out.find_arrow(&arrow) == nullptr) {
        ctx.out.arrows.push_back({&arrow, role, std::move(bind_id)});
    }
}

// ADR-067 item 4: `startTransition(() => setX(v))`: one parameterless arrow whose whole body is
// one state-setter call, since a transition mark belongs to a state write (TESSERA_IR_TRANSITION).
bool is_transition_start_call(const Context& ctx, const Expr& call) {
    if (call.operands.size() != 2 || !call.operands[1] ||
        call.operands[1]->kind != ExprKind::Arrow) {
        return false;
    }
    const Expr& arrow = *call.operands[1];
    if (!arrow.params.empty() || arrow.operands.size() != 1 || !arrow.operands[0]) {
        return false;
    }
    const Expr& body = *arrow.operands[0];
    if (body.kind != ExprKind::Call || body.operands.empty() || !body.operands[0] ||
        body.operands[0]->kind != ExprKind::Identifier) {
        return false;
    }
    const Symbol* setter = ctx.out.find(body.operands[0]->text);
    return setter != nullptr && setter->kind == SymbolKind::StateSetter;
}

bool is_setter_call(const Context& ctx, const Expr& expr) {
    // `guard && call(...)` (issue #236): the guard is a pure expression, the call is checked below.
    if (expr.kind == ExprKind::Binary && expr.text == "&&" && expr.operands.size() == 2) {
        return expr.operands[1]->kind == ExprKind::Call && is_setter_call(ctx, *expr.operands[1]);
    }
    // Issue #1705: `condition ? call(...) : call(...)` — one conditional statement whose two arms
    // are each a single call of one of the forms below. The condition is a pure expression the
    // lowering checks (as for `if`); a nested ternary or a guarded call in an arm is a different
    // statement shape and stays out, exactly as lowering accepts it. Lowering turns the statement
    // into one `If` action, the same IR an `if`/`else` produces.
    if (expr.kind == ExprKind::Conditional && expr.operands.size() == 3 && expr.operands[0] &&
        expr.operands[1] && expr.operands[2]) {
        return expr.operands[1]->kind == ExprKind::Call && is_setter_call(ctx, *expr.operands[1]) &&
               expr.operands[2]->kind == ExprKind::Call && is_setter_call(ctx, *expr.operands[2]);
    }
    if (expr.kind != ExprKind::Call || expr.operands.empty()) {
        return false;
    }
    const Expr& callee = *expr.operands[0];
    if (callee.kind == ExprKind::Identifier) {
        // ADR-066 item 4: `dispatch({ type: "x" })` is a state update like a setter call, so a
        // handler body made of dispatch calls is an inline handler and needs no native binding.
        if (is_dispatch_call(ctx, expr)) {
            return true;
        }
        // `focusFirst()`: descend into the component's one `focus="first"` Overlay (ArrowDown
        // into a listbox that opened while typing). No symbol: like `e.stopPropagation` below,
        // the receiver is the component itself, and lowering rejects it when the component has
        // no such Overlay (or more than one).
        if (callee.text == "focusFirst" && expr.operands.size() == 1 &&
            ctx.out.find(callee.text) == nullptr) {
            return true;
        }
        const Symbol* symbol = ctx.out.find(callee.text);
        if (symbol != nullptr && symbol->kind == SymbolKind::TransitionStart) {
            return is_transition_start_call(ctx, expr);
        }
        if (symbol != nullptr && symbol->kind == SymbolKind::Prop) {
            // A callback prop call (`onChange()`): lowering emits it as a `CallProp` action in
            // an inline handler or effect exactly as in an event handler, so it needs no native
            // region either. The callback type check (`check_callback_calls`) still owns that
            // the prop really is a callback and the argument fits it.
            return true;
        }
        return symbol != nullptr && symbol->kind == SymbolKind::StateSetter;
    }
    // Before the animated `.set` form so a service method named `set` is not shadowed. ADR-050 3.1
    // item 4: `nav.push(route)` on a `useService` binding is a side effect a handler can run.
    if (is_service_call(ctx, expr)) {
        return true;
    }
    // ADR-115: `save.mutate(a, b)` on a `useMutation` binding is a side effect like a service call.
    if (mutate_receiver(ctx.out, expr) != nullptr) {
        return true;
    }
    if (callee.kind == ExprKind::Member && callee.text == "set" && !callee.operands.empty() &&
        callee.operands[0]->kind == ExprKind::Identifier) {
        const Symbol* symbol = ctx.out.find(callee.operands[0]->text);
        return symbol != nullptr && symbol->kind == SymbolKind::AnimatedValue;
    }
    // ADR-100: `e.stopPropagation()` on the handler's event parameter (not an analysed symbol);
    // lowering checks it is the arrow's own first parameter. `e.preventDefault()` (issue #1327)
    // rides the same gate: a handler asks the dispatcher to skip its default action.
    if (callee.kind == ExprKind::Member &&
        (callee.text == "stopPropagation" || callee.text == "preventDefault") &&
        expr.operands.size() == 1 && !callee.operands.empty() &&
        callee.operands[0]->kind == ExprKind::Identifier) {
        return ctx.out.find(callee.operands[0]->text) == nullptr;
    }
    // `r.focus()` / `r.blur()` on a `useRef` name (issue #226).
    if (callee.kind == ExprKind::Member && is_ref_host_method(callee.text) &&
        !callee.operands.empty() && callee.operands[0]->kind == ExprKind::Identifier) {
        const Symbol* symbol = ctx.out.find(callee.operands[0]->text);
        return symbol != nullptr && symbol->kind == SymbolKind::Ref;
    }
    return false;
}

// Spec 9.2, extended by ADR-066 item 2: a handler body may also hold `if`/`else`, `const` and an
// early `return;`, as lowering accepts; another body is still `TESSERA_REACT_BIND_MISSING`. Issue
// #1705 adds the ternary statement of `is_setter_call`, so both passes name the same statements.
bool is_handler_statement(const Context& ctx, const Expr& statement);

// The statements of one `if`/`else` branch, which are handler statements too. An `else if` nests an
// `If` directly rather than wrapping it in a `Block`, so both shapes are accepted here.
bool is_handler_branch(const Context& ctx, const Expr& branch) {
    if (branch.kind == ExprKind::If) {
        return is_handler_statement(ctx, branch);
    }
    if (branch.kind != ExprKind::Block) {
        return false;
    }
    return std::all_of(branch.operands.begin(), branch.operands.end(),
                       [&](const jsx::ExprPtr& statement) {
                           return statement && is_handler_statement(ctx, *statement);
                       });
}

bool is_handler_statement(const Context& ctx, const Expr& statement) {
    if (statement.kind == ExprKind::If) {
        // `if (cond) <branch> [else <branch>]`: the condition is a pure expression, which the
        // lowering checks, and both branches must be handler statements.
        if (statement.operands.size() < 2 || statement.operands.size() > 3) {
            return false;
        }
        if (!is_handler_branch(ctx, *statement.operands[1])) {
            return false;
        }
        return statement.operands.size() == 2 || is_handler_branch(ctx, *statement.operands[2]);
    }
    if (statement.kind == ExprKind::ForOf) {
        // ADR-111 item 1: `for (const x of <list>) <block>`; the source is checked by lowering.
        return statement.operands.size() == 2 && statement.operands[0] != nullptr &&
               statement.operands[1] != nullptr && is_handler_branch(ctx, *statement.operands[1]);
    }
    if (statement.kind == ExprKind::Const) {
        // `const x = <PureExpr>;`: one initializer, which the lowering inlines.
        // An array pattern is only the destructuring of an awaited `Promise` join (async_join.cpp).
        return statement.operands.size() == 1 && statement.operands[0] != nullptr &&
               statement.array_pattern.empty();
    }
    if (statement.kind == ExprKind::Return) {
        // An early `return;` ends the body. A value is a preview-body return, which
        // `check_preview_body` handles separately.
        return statement.operands.empty();
    }
    return is_setter_call(ctx, statement);
}

// Spec 9.2. An empty body is not a handler of this form (least committal; decision 4 is silent).
bool is_setter_only(const Context& ctx, const Expr& arrow) {
    return !arrow.operands.empty() && std::all_of(arrow.operands.begin(), arrow.operands.end(),
                                                  [&](const jsx::ExprPtr& statement) {
                                                      return statement &&
                                                             is_handler_statement(ctx, *statement);
                                                  });
}

// Spec 9.3: the body of a native handler is its preview body: setter calls and animated `.set(...)`
// calls, then optionally a final `return <PureExpr>;`. Neither finding stops code generation, so
// both are warnings; lowering gives such a handler no preview.
void check_preview_body(Context& ctx, const jsx::Statement& statement) {
    const Expr& arrow = *statement.init;
    const std::string name = statement.names.empty() ? std::string() : statement.names[0];
    if (arrow.operands.empty()) {
        ctx.warning("TESSERA_REACT_NO_PREVIEW_BODY",
                    "native handler `" + name +
                        "` has an empty body, so the designer does nothing for its event",
                    statement.span,
                    "write the preview body: setter calls, and optionally a final `return`");
        return;
    }
    std::size_t count = arrow.operands.size();
    if (arrow.operands.back()->kind == ExprKind::Return) {
        --count;
    }
    const bool in_rules =
        std::all_of(arrow.operands.begin(), arrow.operands.begin() + static_cast<long>(count),
                    [&](const jsx::ExprPtr& body) { return is_handler_statement(ctx, *body); });
    if (!in_rules) {
        ctx.warning("TESSERA_REACT_PREVIEW_BODY",
                    "the body of native handler `" + name +
                        "` is not a preview body, so the designer does nothing for its event",
                    statement.span,
                    "keep only setter calls and a final `return <expression>;`; the C++ in "
                    "the protected region is the real behavior");
    }
}

// ADR-124: each async handler or chain owns one slot of its component; the bound is 8.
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

void classify_declared_arrow(Context& ctx, const jsx::Statement& statement) {
    const Expr& arrow = *statement.init;
    if (arrow.is_async && !statement.bind_id.empty()) {
        ctx.error("TESSERA_JSX_SUBSET_ASYNC",
                  "an async handler is an inline body: a native `bind::` region cannot hold an "
                  "`await`",
                  statement.span, "remove the `bind::` annotation");
    }
    if (!statement.bind_id.empty()) {
        add_arrow(ctx, arrow, ArrowRole::NativeHandler, statement.bind_id);
        check_preview_body(ctx, statement);
    } else if (arrow.is_async || uses_async(arrow) ? is_handler_body(ctx, arrow)
                                                   : is_setter_only(ctx, arrow)) {
        add_arrow(ctx, arrow, ArrowRole::InlineHandler);
        count_async_slot(ctx, arrow);
        check_async_handler(ctx, arrow);
    } else if (arrow.is_async) {
        ctx.error("TESSERA_JSX_SUBSET_ASYNC",
                  "this async handler body is not made of setter calls, `await`, `try` and "
                  "chains of async service calls",
                  statement.span,
                  "an `await` in a `catch` or `finally` body, a loop or a promise helper is not "
                  "supported");
        add_arrow(ctx, arrow, ArrowRole::Other);
    } else {
        const std::string name = statement.names.empty() ? std::string() : statement.names[0];
        ctx.error(
            "TESSERA_REACT_BIND_MISSING",
            "handler `" + name +
                "` has no `// Note: bind::<id>` annotation and its body is not made of setter "
                "calls, service calls and conditional calls only",
            statement.span,
            "add `// Note: bind::<id>` on the line before it, or reduce the body to setter "
            "calls and conditional calls");
        add_arrow(ctx, arrow, ArrowRole::Other);
    }
}

// The return of an effect body: only `return () => ...;` as the last statement is a cleanup.
class EffectReturnChecker {
public:
    EffectReturnChecker(Context& ctx, const Expr& effect)
        : ctx_(ctx),
          effect_(effect) {}

    const Expr* find_cleanup() {
        if (effect_.arrow_block_body && !effect_.operands.empty()) {
            const Expr& last = *effect_.operands.back();
            if (last.kind == ExprKind::Return && last.operands.size() == 1 &&
                last.operands[0]->kind == ExprKind::Arrow) {
                valid_ = &last;
                return last.operands[0].get();
            }
        }
        return nullptr;
    }

    void operator()(const Expr& expr) {
        if (expr.kind == ExprKind::Return && &expr != valid_) {
            report(expr);
        }
        for_each_child(expr, *this);
    }

private:
    void report(const Expr& expr) {
        const bool last_statement =
            effect_.arrow_block_body && &expr == effect_.operands.back().get();
        ctx_.error("TESSERA_REACT_EFFECT_RETURN",
                   last_statement ? "the final `return` of an effect must return a cleanup arrow "
                                    "function"
                                  : "`return` is only allowed as the last statement of an effect "
                                    "body, in the form of a cleanup",
                   expr.span, "write the cleanup as `return () => { ... };` at the end");
    }

    Context& ctx_;
    const Expr& effect_;
    const Expr* valid_ = nullptr;
};

// One statement of an inline effect body or cleanup: a handler statement, a timer start (also as
// `const t = setTimeout(...)`, which records the handle) or a clear of a recorded handle.
bool is_effect_statement(const Context& ctx, const Expr& statement,
                         std::vector<std::string>& handles) {
    if (statement.kind == ExprKind::Const && statement.operands.size() == 1 &&
        statement.operands[0] && is_timer_start_call(ctx, *statement.operands[0])) {
        handles.push_back(statement.text);
        return true;
    }
    if (statement.kind == ExprKind::Const && statement.operands.size() == 1 &&
        statement.operands[0] && is_awaited_service_call(ctx, *statement.operands[0])) {
        return true;
    }
    return is_timer_start_call(ctx, statement) || is_timer_clear_call(ctx, statement, handles) ||
           is_clock_call(ctx, statement) || is_await_sleep(ctx, statement) ||
           is_awaited_service_call(ctx, statement) || is_try_statement(ctx, statement) ||
           is_handler_statement(ctx, statement);
}

// An effect with no annotation needs no native region when its body and cleanup (#1235) are both
// setter, dispatch, service and timer calls; the cleanup is the last statement, the body the rest.
bool inline_effect_shape(const Context& ctx, const EffectInfo& effect) {
    std::vector<std::string> handles;
    const auto& statements = effect.body->operands;
    const auto body_end = effect.cleanup == nullptr ? statements.end() : statements.end() - 1;
    if (effect.cleanup == nullptr && statements.empty()) {
        return false;
    }
    const bool body_ok =
        std::all_of(statements.begin(), body_end, [&](const jsx::ExprPtr& statement) {
            return statement && is_effect_statement(ctx, *statement, handles);
        });
    if (!body_ok || effect.cleanup == nullptr) {
        return body_ok;
    }
    const auto& cleanup = effect.cleanup->operands;
    return !cleanup.empty() &&
           std::all_of(cleanup.begin(), cleanup.end(), [&](const jsx::ExprPtr& statement) {
               return statement && is_effect_statement(ctx, *statement, handles);
           });
}

// ADR-104 decision 2: an async effect is an inline body (no native region can hold an `await`)
// with no cleanup, because the run is cancelled for it on a dependency change and on unmount.
void check_async_effect(Context& ctx, const EffectInfo& effect) {
    constexpr std::string_view kShape =
        "an async effect body is setter, dispatch, service and timer calls and `await sleep(ms)`";
    if (!effect.bind_id.empty()) {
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
    }
}

void classify_effects(Context& ctx) {
    for (auto& effect : ctx.out.effects) {
        add_arrow(ctx, *effect.body, ArrowRole::Effect, effect.bind_id);
        EffectReturnChecker checker(ctx, *effect.body);
        effect.cleanup = checker.find_cleanup();
        effect.inline_body = effect.bind_id.empty() && inline_effect_shape(ctx, effect);
        if (effect.body->is_async) {
            check_async_effect(ctx, effect);
        }
        if (effect.cleanup != nullptr) {
            add_arrow(ctx, *effect.cleanup, ArrowRole::Cleanup,
                      effect.bind_id.empty() ? std::string() : effect.bind_id + "_cleanup");
        }
        for (const auto& statement : effect.body->operands) {
            checker(*statement);
        }
    }
}

// Arrows not tied to a statement: a JSX attribute value, a `.map` callback, or anything else.
class ArrowCollector {
public:
    explicit ArrowCollector(Context& ctx)
        : ctx_(ctx) {}

    void operator()(const Expr& expr) {
        visit(expr, false);
    }

    void operator()(const jsx::JsxNode& node) {
        visit_jsx(node);
    }

private:
    void visit(const Expr& expr, bool attribute_value) {
        if (expr.kind == ExprKind::Arrow) {
            const bool known = ctx_.out.find_arrow(&expr) != nullptr;
            add_arrow(ctx_, expr, attribute_value ? ArrowRole::EventArrow : ArrowRole::Other);
            if (!known && attribute_value) {
                count_async_slot(ctx_, expr);
                check_async_handler(ctx_, expr);
            } else if (!known && expr.is_async) {
                ctx_.error("TESSERA_JSX_SUBSET_ASYNC",
                           "`async` is only supported on a handler, not on this function",
                           expr.span, "declare the handler as `const save = async () => { ... }`");
            }
        } else if (expr.kind == ExprKind::Call && expr.operands.size() == 2 &&
                   expr.operands[0]->kind == ExprKind::Member && expr.operands[0]->text == "map" &&
                   expr.operands[1]->kind == ExprKind::Arrow) {
            add_arrow(ctx_, *expr.operands[1], ArrowRole::ListCallback);
        }
        for (const auto& operand : expr.operands) {
            visit(*operand, false);
        }
        for (const auto& property : expr.properties) {
            if (property.value) {
                visit(*property.value, false);
            }
        }
        if (expr.jsx) {
            visit_jsx(*expr.jsx);
        }
    }

    void visit_jsx(const jsx::JsxNode& node) {
        for (const auto& attribute : node.attributes) {
            if (attribute.expr) {
                visit(*attribute.expr, attribute.expr->kind == ExprKind::Arrow);
            }
        }
        if (node.expr) {
            visit(*node.expr, false);
        }
        for (const auto& child : node.children) {
            visit_jsx(*child);
        }
    }

    Context& ctx_;
};

} // namespace

namespace arrow_detail {
bool handler_statement(const Context& ctx, const Expr& statement) {
    return is_handler_statement(ctx, statement);
}
bool setter_only(const Context& ctx, const Expr& arrow) {
    return is_setter_only(ctx, arrow);
}
} // namespace arrow_detail

bool is_inline_handler_arrow(const Context& ctx, const Expr& arrow) {
    return arrow.params.empty() && is_setter_only(ctx, arrow);
}

void classify_arrows(Context& ctx) {
    const auto& body = ctx.item.body;
    for (const auto& statement : body) {
        if (statement.kind == StatementKind::Const && statement.init &&
            statement.init->kind == ExprKind::Arrow) {
            classify_declared_arrow(ctx, statement);
        }
    }
    classify_effects(ctx);
    ArrowCollector collector(ctx);
    for (const auto& statement : body) {
        if (statement.init) {
            collector(*statement.init);
        }
    }
    if (ctx.item.returned) {
        collector(*ctx.item.returned);
    }
    std::stable_sort(ctx.out.arrows.begin(), ctx.out.arrows.end(),
                     [](const ArrowInfo& a, const ArrowInfo& b) {
                         return a.arrow->span.offset < b.arrow->span.offset;
                     });
}

} // namespace tessera::compiler::rules
