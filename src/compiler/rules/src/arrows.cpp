// SPDX-License-Identifier: MIT

// Arrow roles (docs/specs/jsx-subset-v1.md section 9, docs/design/jsx-ir-lowering.md decision 4)
// and `return` placement in effect bodies (section 7).

#include "expr_walk.hpp"
#include "reporter.hpp"

#include <algorithm>

namespace tessera::compiler::rules {
namespace {

using jsx::Expr;
using jsx::ExprKind;
using jsx::StatementKind;

void add_arrow(Context& ctx, const Expr& arrow, ArrowRole role, std::string bind_id = {}) {
    if (ctx.out.find_arrow(&arrow) == nullptr) {
        ctx.out.arrows.push_back({&arrow, role, std::move(bind_id)});
    }
}

// ADR-067 item 4: `startTransition(() => setX(v))`. The argument is one parameterless arrow whose
// whole body is one state-setter call: a transition mark belongs to a state write (the validator's
// `TESSERA_IR_TRANSITION`), so a dispatch, an animated `.set` or a service call has nothing to
// mark.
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
        const Symbol* symbol = ctx.out.find(callee.text);
        if (symbol != nullptr && symbol->kind == SymbolKind::TransitionStart) {
            return is_transition_start_call(ctx, expr);
        }
        return symbol != nullptr && symbol->kind == SymbolKind::StateSetter;
    }
    // Checked before the animated `.set` form so a service method named `set` is not shadowed by
    // it. ADR-050 section 3.1 item 4: `nav.push(route)` on a `useService` binding is a side effect
    // an inline handler can run, so a body made of such calls needs no native binding.
    if (is_service_call(ctx, expr)) {
        return true;
    }
    // ADR-115: `save.mutate(a, b)` on a `useMutation` binding is a side effect an inline handler
    // can run, like a service call.
    if (mutate_receiver(ctx.out, expr) != nullptr) {
        return true;
    }
    if (callee.kind == ExprKind::Member && callee.text == "set" && !callee.operands.empty() &&
        callee.operands[0]->kind == ExprKind::Identifier) {
        const Symbol* symbol = ctx.out.find(callee.operands[0]->text);
        return symbol != nullptr && symbol->kind == SymbolKind::AnimatedValue;
    }
    // ADR-100: `e.stopPropagation()` on the handler's event parameter. A parameter is not an
    // analysed symbol, so the receiver must simply not be one; lowering checks it is the arrow's
    // own first parameter.
    if (callee.kind == ExprKind::Member && callee.text == "stopPropagation" &&
        expr.operands.size() == 1 && !callee.operands.empty() &&
        callee.operands[0]->kind == ExprKind::Identifier) {
        return ctx.out.find(callee.operands[0]->text) == nullptr;
    }
    // `r.focus()` / `r.blur()` on a `useRef` name (issue #226).
    if (callee.kind == ExprKind::Member && (callee.text == "focus" || callee.text == "blur") &&
        !callee.operands.empty() && callee.operands[0]->kind == ExprKind::Identifier) {
        const Symbol* symbol = ctx.out.find(callee.operands[0]->text);
        return symbol != nullptr && symbol->kind == SymbolKind::Ref;
    }
    return false;
}

// Spec 9.2, extended by ADR-066 item 2: a handler body may also hold `if`/`else`, `const` and an
// early `return;`. Each is checked here so the role classification sees the same set of forms the
// lowering accepts; a body outside them is still `TESSERA_REACT_BIND_MISSING`.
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
    if (statement.kind == ExprKind::Const) {
        // `const x = <PureExpr>;`: one initializer, which the lowering inlines.
        return statement.operands.size() == 1 && statement.operands[0] != nullptr;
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
                    [&](const jsx::ExprPtr& body) { return is_setter_call(ctx, *body); });
    if (!in_rules) {
        ctx.warning("TESSERA_REACT_PREVIEW_BODY",
                    "the body of native handler `" + name +
                        "` is not a preview body, so the designer does nothing for its event",
                    statement.span,
                    "keep only setter calls and a final `return <expression>;`; the C++ in "
                    "the protected region is the real behavior");
    }
}

void classify_declared_arrow(Context& ctx, const jsx::Statement& statement) {
    const Expr& arrow = *statement.init;
    if (!statement.bind_id.empty()) {
        add_arrow(ctx, arrow, ArrowRole::NativeHandler, statement.bind_id);
        check_preview_body(ctx, statement);
    } else if (is_setter_only(ctx, arrow)) {
        add_arrow(ctx, arrow, ArrowRole::InlineHandler);
    } else {
        const std::string name = statement.names.empty() ? std::string() : statement.names[0];
        ctx.error(
            "TESSERA_REACT_BIND_MISSING",
            "handler `" + name +
                "` has no `// Note: bind::<id>` annotation and its body is not made of setter "
                "calls only",
            statement.span,
            "add `// Note: bind::<id>` on the line before it, or reduce the body to setter "
            "calls");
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

// ADR-104: the timer calls an effect body may hold. The callee must be the global (a component
// symbol of the same name shadows it), so a user's own `setTimeout` handler is never mistaken.
bool is_global_call(const Context& ctx, const Expr& expr, std::string_view first,
                    std::string_view second) {
    if (expr.kind != ExprKind::Call || expr.operands.empty() || !expr.operands[0] ||
        expr.operands[0]->kind != ExprKind::Identifier) {
        return false;
    }
    const std::string& name = expr.operands[0]->text;
    return (name == first || name == second) && ctx.out.find(name) == nullptr;
}

// The callback of a timer: a parameterless arrow made of setter calls only, or the name of a
// declared inline handler. A native (`bind::`) handler is not accepted: the timer runs inside the
// generated base, which has no thunk to the developer class for it.
bool is_timer_callback(const Context& ctx, const Expr& callback) {
    if (callback.kind == ExprKind::Arrow) {
        return callback.params.empty() && is_setter_only(ctx, callback);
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

// `setTimeout(cb, ms)` / `setInterval(cb, ms)`.
bool is_timer_start_call(const Context& ctx, const Expr& expr) {
    return is_global_call(ctx, expr, "setTimeout", "setInterval") && expr.operands.size() == 3 &&
           expr.operands[1] && expr.operands[2] && is_timer_callback(ctx, *expr.operands[1]);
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

// ADR-104 decision 2: `await sleep(ms)`, the step boundary of an async effect. `sleep` is the
// global (a component symbol of the same name shadows it). The parser lets `await` through only
// inside the body of a `useAsyncEffect` arrow, so no other body can hold this form.
bool is_await_sleep(const Context& ctx, const Expr& expr) {
    if (expr.kind != ExprKind::Unary || expr.text != "await" || expr.operands.size() != 1 ||
        !expr.operands[0]) {
        return false;
    }
    const Expr& call = *expr.operands[0];
    return is_global_call(ctx, call, "sleep", "sleep") && call.operands.size() == 2 &&
           call.operands[1] != nullptr;
}

// Issue #1524: `await svc.method(args)`; that the method is `async` is service.cpp's rule.
bool is_awaited_service_call(const Context& ctx, const Expr& expr) {
    return expr.kind == ExprKind::Unary && expr.text == "await" && expr.operands.size() == 1 &&
           expr.operands[0] && is_service_call(ctx, *expr.operands[0]);
}

// A statement of an async effect's try, catch or finally body: a handler statement, an awaited call
// (also `const r = await ...`), `await sleep(ms)` or a nested `try`; no `await` in catch/finally.
bool is_try_body_statement(const Context& ctx, const Expr& statement, bool allow_await);

bool is_try_block(const Context& ctx, const Expr& block, bool allow_await) {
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

bool is_try_body_statement(const Context& ctx, const Expr& statement, bool allow_await) {
    const bool bound = statement.kind == ExprKind::Const && statement.operands.size() == 1 &&
                       statement.operands[0] &&
                       is_awaited_service_call(ctx, *statement.operands[0]);
    if (allow_await &&
        (bound || is_awaited_service_call(ctx, statement) || is_await_sleep(ctx, statement))) {
        return true;
    }
    return is_try_statement(ctx, statement) || is_handler_statement(ctx, statement);
}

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
           is_await_sleep(ctx, statement) || is_awaited_service_call(ctx, statement) ||
           is_try_statement(ctx, statement) || is_handler_statement(ctx, statement);
}

// An effect with no annotation needs no native region when its body and its cleanup (#1235) are
// both setter, dispatch, service and timer calls. The cleanup is the body's last statement, so the
// body proper is every statement before it; it may be empty when the effect only has a cleanup.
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
            add_arrow(ctx_, expr, attribute_value ? ArrowRole::EventArrow : ArrowRole::Other);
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
