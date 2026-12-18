// SPDX-License-Identifier: MIT

// Control flow in a handler body (ADR-066 item 2): `if`/`else` becomes one `If` action, `const` a
// local that is inlined, and an early `return;` ends the list it appears in. Split out of
// `handler_actions.cpp` when that file reached the 500-line hard limit; the subject is the
// statement forms, not the calls they contain.

#include "handler_control_internal.hpp"

#include <algorithm>

namespace tessera::compiler::lowering::internal {

namespace {
constexpr std::string_view kBodyRule =
    "an inline handler body is a sequence of setter calls and animated-value `.set(...)` calls "
    "(jsx-subset-v1.md section 9.2)";
} // namespace

// Issue #1705: one conditional call statement as one action.
//
//   * `condition ? call(...) : call(...)` is an `If` action whose `guard` is the condition and
//     whose two one-action lists are the arms — the same IR an `if`/`else` statement of the two
//     calls produces, so the evaluator, the validator and codegen need no new case. Each arm is a
//     single call of the forms a sequential body allows (`lower_call_action`); a nested ternary or
//     a guarded call in an arm is a different shape and is rejected by the caller.
//   * `!guard && call(...)` is the guarded form the sequential body already accepts, with the
//     negation spelled out: one action whose `guard` is `!guard`, so it runs only when `guard`
//     does not hold. (A plain `guard && call(...)` keeps the existing path below, unchanged.)
//
// Null with no error when the statement is neither form, so the caller reports the body rule.
std::optional<ir::Action> lower_conditional_call(HookState& state, const jsx::Expr& statement,
                                                 const jsx::Expr& arrow, ComponentNames& names) {
    if (statement.kind == jsx::ExprKind::Conditional && statement.operands.size() == 3 &&
        statement.operands[0] && statement.operands[1] && statement.operands[2]) {
        ir::ExprPtr condition = lower_component_expression(state, *statement.operands[0], names);
        if (state.error || !condition) {
            return std::nullopt;
        }
        std::optional<ir::Action> then_action =
            lower_call_action(state, *statement.operands[1], arrow, names);
        if (state.error || !then_action) {
            return std::nullopt;
        }
        std::optional<ir::Action> else_action =
            lower_call_action(state, *statement.operands[2], arrow, names);
        if (state.error || !else_action) {
            return std::nullopt;
        }
        ir::Action action;
        action.kind = ir::ActionKind::If;
        action.guard = std::move(condition);
        action.then_actions.push_back(std::move(*then_action));
        action.else_actions.push_back(std::move(*else_action));
        return action;
    }
    if (statement.kind == jsx::ExprKind::Binary && statement.text == "&&" &&
        statement.operands.size() == 2 && statement.operands[0] && statement.operands[1] &&
        statement.operands[0]->kind == jsx::ExprKind::Unary && statement.operands[0]->text == "!" &&
        statement.operands[0]->operands.size() == 1 && statement.operands[0]->operands[0] &&
        statement.operands[1]->kind == jsx::ExprKind::Call) {
        ir::ExprPtr guard = ir::make_unary(
            "!", lower_component_expression(state, *statement.operands[0]->operands[0], names));
        if (state.error || !guard) {
            return std::nullopt;
        }
        std::optional<ir::Action> call =
            lower_call_action(state, *statement.operands[1], arrow, names);
        if (state.error || !call) {
            return std::nullopt;
        }
        call->guard = std::move(guard);
        return call;
    }
    return std::nullopt;
}

// `setTheme(value)` on a writable environment hook (`useThemeState`, #1236): a `set` whose target
// is `env::<name>`. The value is any pure string expression (a ternary included); the validator
// checks it against the environment's declared type once the target prefix is known. The generated
// handler forwards the request to the host, which alone may change an environment value.
std::optional<ir::Action> lower_environment_setter_call(HookState& state, const jsx::Expr& call,
                                                        const jsx::Expr& callee,
                                                        ComponentNames& names) {
    const rules::Symbol* setter = state.context.analysis.find(callee.text);
    if (setter == nullptr || setter->kind != rules::SymbolKind::StateSetter) {
        return std::nullopt;
    }
    const rules::EnvironmentInfo* env = nullptr;
    for (const rules::EnvironmentInfo& candidate : state.context.analysis.environment) {
        if (candidate.writable && candidate.statement == setter->statement) {
            env = &candidate;
        }
    }
    if (env == nullptr) {
        return std::nullopt; // a plain `useState` setter: the state setter path handles it
    }
    if (call.operands.size() != 2) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "setter `" + callee.text + "` takes exactly one value", call.span, kBodyRule);
        return std::nullopt;
    }
    ir::ExprPtr value = lower_component_expression(state, *call.operands[1], names);
    if (!value) {
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = "env::" + env->name;
    action.value = std::move(value);
    return action;
}

std::optional<ir::Action> lower_call_action(HookState& state, const jsx::Expr& statement,
                                            const jsx::Expr& arrow, ComponentNames& names) {
    if (statement.kind != jsx::ExprKind::Call || statement.operands.empty() ||
        !statement.operands[0]) {
        return std::nullopt;
    }
    const jsx::Expr& callee = *statement.operands[0];
    // Issue #1612: a call through a handler-carrying static context is matched before the other
    // receiver forms, since a record context's handler field is an ordinary member call.
    if (std::optional<ir::Action> context_call =
            lower_context_handler_call(state, statement, callee, names);
        context_call || state.error) {
        return context_call;
    }
    // A service method is matched first: its name may be `focus` or `set`, and the receiver's
    // symbol kind, not the method name, says which form this is.
    if (callee.kind == jsx::ExprKind::Member && callee.operands.size() == 1 && callee.operands[0] &&
        callee.operands[0]->kind == jsx::ExprKind::Identifier) {
        std::optional<ir::Action> service = lower_service_call(state, statement, callee, names);
        if (service || state.error) {
            return service;
        }
        std::optional<ir::Action> mutate = lower_mutate_call(state, statement, callee, names);
        if (mutate || state.error) {
            return mutate;
        }
    }
    // ADR-100: `e.stopPropagation()` where `e` is the handler's first parameter, and issue
    // #1327's `e.preventDefault()` on the same receiver: both ask the dispatcher to skip a
    // default (propagation, or the event's default action) once the handler returns.
    if (callee.kind == jsx::ExprKind::Member &&
        (callee.text == "stopPropagation" || callee.text == "preventDefault") &&
        callee.operands.size() == 1 && callee.operands[0] &&
        callee.operands[0]->kind == jsx::ExprKind::Identifier && !arrow.params.empty() &&
        arrow.params.front() == callee.operands[0]->text) {
        if (statement.operands.size() != 1) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED", "`" + callee.text + "()` takes no arguments",
                      statement.span, kBodyRule);
            return std::nullopt;
        }
        ir::Action action;
        action.kind = callee.text == "stopPropagation" ? ir::ActionKind::StopPropagation
                                                       : ir::ActionKind::PreventDefault;
        return action;
    }
    if (callee.kind == jsx::ExprKind::Member &&
        (callee.text == "focus" || callee.text == "blur" || callee.text == "scrollIntoView" ||
         callee.text == "scrollTo" || callee.text == "scrollBy") &&
        callee.operands.size() == 1 && callee.operands[0] &&
        callee.operands[0]->kind == jsx::ExprKind::Identifier) {
        return callee.text == "scrollTo" || callee.text == "scrollBy"
                   ? lower_ref_scroll(state, statement, callee, names)
                   : lower_ref_focus(state, statement, callee);
    }
    if (callee.kind == jsx::ExprKind::Member && callee.text == "set" &&
        callee.operands.size() == 1 && callee.operands[0] &&
        callee.operands[0]->kind == jsx::ExprKind::Identifier) {
        return lower_animated_set(state, statement, callee, names);
    }
    if (callee.kind == jsx::ExprKind::Identifier) {
        // ADR-104: `setTimeout`, `setInterval`, `clearTimeout` and `clearInterval` in an effect
        // body.
        if (std::optional<ir::Action> timer = lower_timer_call(state, statement, callee, names);
            timer || state.error) {
            return timer;
        }
        // ADR-067 item 4: `startTransition(() => setX(v))` is the setter call with a transition
        // mark, so it is matched before the plain setter path.
        std::optional<ir::Action> transition =
            lower_transition_call(state, statement, callee, names);
        if (transition || state.error) {
            return transition;
        }
        // ADR-066 item 4: a dispatch is a state update, not a value, so it is matched before the
        // setter path (which looks up a setter symbol and would not find one).
        std::optional<ir::Action> dispatch = lower_dispatch_call(state, statement, callee);
        if (dispatch) {
            return dispatch;
        }
        // `focusFirst()`: move focus into the component's one `focus="first"` Overlay. The
        // action carries no target; codegen resolves the binding (and errors when there is not
        // exactly one), because lowering a handler cannot see the whole component tree here.
        if (callee.text == "focusFirst") {
            if (statement.operands.size() != 1) {
                fail_hook(state, "TESSERA_IR_UNSUPPORTED", "`focusFirst()` takes no arguments",
                          statement.span, kBodyRule);
                return std::nullopt;
            }
            ir::Action action;
            action.kind = ir::ActionKind::OverlayFocusFirst;
            return action;
        }
        if (const rules::Symbol* setter = state.context.analysis.find(callee.text);
            setter != nullptr && setter->kind == rules::SymbolKind::StateSetter) {
            // The setter of a writable environment hook (`useThemeState`, #1236) is not a state
            // cell: it becomes a `set` on `env::<name>`, which the generated handler forwards to
            // the host. A read-only environment hook has no setter symbol at all.
            if (std::optional<ir::Action> action =
                    lower_environment_setter_call(state, statement, callee, names);
                action.has_value() || state.error) {
                return action;
            }
        }
        std::optional<ir::Action> action = lower_setter_call(state, statement, callee, names);
        if (!action && !state.error) {
            action = lower_callback_call(state, statement, callee, arrow, names);
        }
        return action;
    }
    return std::nullopt;
}

// `startTransition(() => setX(v))` (ADR-067 item 4, docs/specs/pending-ui-v1.md section 5). It
// lowers to the action the inner setter call would lower to, plus `transition: true`. The argument
// is one parameterless arrow with one state-setter call; the analyzer checked the shape, and the
// check is repeated here so a hand-built analysis cannot reach the validator with an unmarkable
// action.
std::optional<ir::Action> lower_transition_call(HookState& state, const jsx::Expr& call,
                                                const jsx::Expr& callee, ComponentNames& names) {
    const rules::Symbol* start = state.context.analysis.find(callee.text);
    if (start == nullptr || start->kind != rules::SymbolKind::TransitionStart) {
        return std::nullopt; // not a startTransition: the caller tries the other call forms
    }
    constexpr std::string_view kShape = "a transition is `startTransition(() => setX(value))`: one "
                                        "arrow with one state setter call";
    const jsx::Expr* arrow = call.operands.size() == 2 ? call.operands[1].get() : nullptr;
    if (arrow == nullptr || arrow->kind != jsx::ExprKind::Arrow || !arrow->params.empty() ||
        arrow->operands.size() != 1 || !arrow->operands[0]) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED", kShape, call.span);
        return std::nullopt;
    }
    const jsx::Expr& inner = *arrow->operands[0];
    if (inner.kind != jsx::ExprKind::Call || inner.operands.empty() || !inner.operands[0] ||
        inner.operands[0]->kind != jsx::ExprKind::Identifier) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED", kShape, inner.span);
        return std::nullopt;
    }
    std::optional<ir::Action> action = lower_setter_call(state, inner, *inner.operands[0], names);
    if (!action) {
        if (!state.error) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED", kShape, inner.span);
        }
        return std::nullopt;
    }
    action->transition = true;
    return action;
}

// `dispatch({ type: "x" })` (ADR-066 item 4). The generated listener indexes the state's dispatch
// table by the `type` literal and calls the handler that case became, so the IR action carries the
// cell's id and the literal — no handler id, because which one runs is the table's answer.
//
// The argument has to be an object literal with a string-literal `type`: the table is keyed by a
// literal, so a computed type would need a run-time lookup. A second member is the payload the
// limited form does not have.
std::optional<ir::Action> lower_dispatch_call(HookState& state, const jsx::Expr& call,
                                              const jsx::Expr& callee) {
    const rules::Symbol* dispatch = state.context.analysis.find(callee.text);
    if (dispatch == nullptr || dispatch->kind != rules::SymbolKind::Dispatch) {
        return std::nullopt; // not a dispatch: the caller tries the other call forms
    }
    constexpr std::string_view kShape =
        "a dispatch is `dispatch({ type: \"x\" })`, where `x` is a `type` of the reducer's action "
        "union";
    if (call.operands.size() != 2 || !call.operands[1]) {
        fail_hook(state, "TESSERA_REACT_REDUCER_FORM", kShape, call.span);
        return std::nullopt;
    }
    const jsx::Expr& argument = *call.operands[1];
    if (argument.kind != jsx::ExprKind::Object) {
        fail_hook(state, "TESSERA_REACT_REDUCER_FORM", kShape, argument.span);
        return std::nullopt;
    }
    const jsx::ObjectProperty* type_property = nullptr;
    for (const jsx::ObjectProperty& property : argument.properties) {
        if (property.key == "type") {
            type_property = &property;
            continue;
        }
        // A payload the limited form cannot carry: the dispatch table has no slot for it.
        fail_hook(state, "TESSERA_REACT_REDUCER_FORM",
                  "`" + property.key +
                      "` is not part of a dispatch in the limited form; an action carries its "
                      "`type` only",
                  property.key_span, kShape);
        return std::nullopt;
    }
    if (type_property == nullptr || !type_property->value ||
        type_property->value->kind != jsx::ExprKind::String) {
        fail_hook(state, "TESSERA_REACT_REDUCER_FORM",
                  "a dispatch needs a `type` whose value is a string literal, because the dispatch "
                  "table is keyed by it",
                  argument.span, kShape);
        return std::nullopt;
    }
    // The state a dispatch belongs to is the one declared by the same statement.
    const rules::Symbol* cell = nullptr;
    for (const rules::Symbol& symbol : state.context.analysis.symbols) {
        if (symbol.kind == rules::SymbolKind::State && symbol.statement == dispatch->statement) {
            cell = &symbol;
            break;
        }
    }
    if (cell == nullptr) {
        fail_hook(state, "TESSERA_IR_UNRESOLVED",
                  "`" + callee.text + "` has no reducer state on its statement", call.span);
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::Dispatch;
    action.target = "state::" + cell->name;
    action.action = type_property->value->text;
    return action;
}

// One `if`/`else` statement as an `If` action (ADR-066 item 2). The condition is a pure bool
// expression; each branch is a `Block` whose statements lower through the same rules as the body
// they appear in, so a nested `if` is an `If` inside a branch list.
std::optional<ir::Action> lower_if_action(HookState& state, const jsx::Expr& statement,
                                          const jsx::Expr& arrow, ComponentNames& names) {
    if (statement.operands.size() < 2 || statement.operands.size() > 3 || !statement.operands[0] ||
        !statement.operands[1]) {
        fail_hook(state, "TESSERA_IR_MALFORMED", "an `if` needs a condition and a branch",
                  statement.span);
        return std::nullopt;
    }
    ir::ExprPtr condition = lower_component_expression(state, *statement.operands[0], names);
    if (state.error || !condition) {
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::If;
    action.guard = std::move(condition);
    action.then_actions = lower_branch(state, *statement.operands[1], arrow, names);
    if (state.error) {
        return std::nullopt;
    }
    if (statement.operands.size() == 3 && statement.operands[2]) {
        action.else_actions = lower_branch(state, *statement.operands[2], arrow, names);
        if (state.error) {
            return std::nullopt;
        }
    }
    return action;
}

// The statements of one `if`/`else` branch. A branch is a `Block` (the parser wraps a bare
// statement in one), except an `else if`, which nests an `If` directly; both shapes are handled
// here.
std::vector<ir::Action> lower_branch(HookState& state, const jsx::Expr& branch,
                                     const jsx::Expr& arrow, ComponentNames& names) {
    std::vector<ir::Action> actions;
    if (branch.kind == jsx::ExprKind::If) {
        std::optional<ir::Action> nested = lower_if_action(state, branch, arrow, names);
        if (state.error || !nested) {
            return actions;
        }
        actions.push_back(std::move(*nested));
        return actions;
    }
    if (branch.kind != jsx::ExprKind::Block) {
        fail_hook(state, "TESSERA_IR_MALFORMED", "an `if` branch is a block", branch.span);
        return actions;
    }
    for (const jsx::ExprPtr& statement : branch.operands) {
        if (!statement) {
            fail_hook(state, "TESSERA_IR_MALFORMED", "a branch statement is missing", branch.span);
            return actions;
        }
        if (statement->kind == jsx::ExprKind::If) {
            std::optional<ir::Action> nested = lower_if_action(state, *statement, arrow, names);
            if (state.error || !nested) {
                return actions;
            }
            actions.push_back(std::move(*nested));
            continue;
        }
        // Issue #1524: the forms of an async effect's try body.
        if (statement->kind == jsx::ExprKind::Try) {
            std::optional<ir::Action> nested = lower_try_action(state, *statement, arrow, names);
            if (state.error || !nested) {
                return actions;
            }
            actions.push_back(std::move(*nested));
            continue;
        }
        if (statement->kind == jsx::ExprKind::Unary && statement->text == "await") {
            std::optional<ir::Action> step = lower_await_statement(state, *statement, names);
            if (!step) {
                return actions;
            }
            actions.push_back(std::move(*step));
            continue;
        }
        if (statement->kind == jsx::ExprKind::Const && statement->operands.size() == 1 &&
            statement->operands[0] && lower_await_const(state, *statement, names, actions)) {
            if (state.error) {
                return actions;
            }
            continue;
        }
        if (statement->kind == jsx::ExprKind::ForOf) {
            std::optional<ir::Action> loop = lower_for_each_action(state, *statement, arrow, names);
            if (state.error || !loop) {
                return actions;
            }
            actions.push_back(std::move(*loop));
            continue;
        }
        if (statement->kind == jsx::ExprKind::Const) {
            if (statement->operands.size() != 1 || !statement->operands[0]) {
                fail_hook(state, "TESSERA_IR_MALFORMED", "a branch local needs one initializer",
                          statement->span);
                return actions;
            }
            names.add_const_local(statement->text, statement->operands[0].get(),
                                  statement->type_annotation
                                      ? lower_written_type(*statement->type_annotation)
                                      : std::nullopt);
            continue;
        }
        // Issue #1533: an early `return;` is a `Return` action; the statements after it in this
        // branch are unreachable, exactly as in TSX and in the generated C++.
        if (statement->kind == jsx::ExprKind::Return) {
            std::optional<ir::Action> early = lower_return_action(state, *statement);
            if (state.error || !early) {
                return actions;
            }
            actions.push_back(std::move(*early));
            continue;
        }
        // Issue #1533: `break;`/`continue;` bind the innermost enclosing loop.
        if (statement->kind == jsx::ExprKind::BreakContinue) {
            std::optional<ir::Action> jump = lower_jump_action(state, *statement);
            if (state.error || !jump) {
                return actions;
            }
            actions.push_back(std::move(*jump));
            continue;
        }
        // Issue #1705: a ternary of two calls, or a `!`-negated single call, in a branch is the
        // same conditional statement the body path accepts (`lower_conditional_call`).
        if (std::optional<ir::Action> conditional =
                lower_conditional_call(state, *statement, arrow, names);
            conditional || state.error) {
            if (!conditional) {
                return actions;
            }
            actions.push_back(std::move(*conditional));
            continue;
        }
        // `guard && call(...)`: the call runs only when the pure guard holds (issue #236), the
        // same guard form the body path accepts (`lower_statements`).
        ir::ExprPtr guard;
        const jsx::Expr* call_statement = statement.get();
        if (statement->kind == jsx::ExprKind::Binary && statement->text == "&&" &&
            statement->operands.size() == 2 && statement->operands[0] && statement->operands[1]) {
            guard = lower_component_expression(state, *statement->operands[0], names);
            if (state.error || !guard) {
                return actions;
            }
            call_statement = statement->operands[1].get();
        }
        // A setter, `.set`, `focus`/`blur` or callback call: the same rules as the body.
        std::optional<ir::Action> action = lower_call_action(state, *call_statement, arrow, names);
        if (!action && !state.error) {
            // A statement with no action form would otherwise end the branch without a word.
            fail_hook(
                state, "TESSERA_IR_UNSUPPORTED",
                "a statement of an `if` branch is a setter call, an animated-value `.set(...)` "
                "call, `focus`/`blur`, a callback or service call, a conditional call, or a "
                "nested `if`",
                statement->span);
        }
        if (state.error || !action) {
            return actions;
        }
        action->guard = std::move(guard);
        actions.push_back(std::move(*action));
    }
    return actions;
}

} // namespace tessera::compiler::lowering::internal
