// SPDX-License-Identifier: MIT

// Inline setter handlers (docs/specs/jsx-subset-v1.md section 9.2, docs/specs/ir-v1.md section
// 2.1): the statements of a setter-call arrow become ordered IR actions.

#include "handler_control_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "record_internal.hpp"
#include "tessera/schema/intrinsics.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kBodyRule =
    "an inline handler body is a sequence of setter calls and animated-value `.set(...)` calls "
    "(jsx-subset-v1.md section 9.2)";

// The `x` of the `useState` statement a setter belongs to.
const rules::Symbol* state_for_setter(const rules::ComponentAnalysis& analysis,
                                      const rules::Symbol& setter) {
    for (const rules::Symbol& symbol : analysis.symbols) {
        if (symbol.kind == rules::SymbolKind::State && symbol.statement == setter.statement) {
            return &symbol;
        }
    }
    return nullptr;
}

} // namespace

// The four call forms a handler body may hold. They are outside the anonymous namespace because the
// control-flow walk in `handler_control.cpp` reaches them through `lower_call_action`
// (`handler_control_internal.hpp` declares them).
// The declared type of a `const [x, setX] = useState<T>(...)` statement, or an empty string when it
// has none or the type has no IR form. The record table decides whether the type names a record.
std::string declared_state_type(const jsx::Statement& declaration) {
    if (declaration.init == nullptr || declaration.init->type_args.empty() ||
        !declaration.init->type_args[0]) {
        return {};
    }
    const std::optional<std::string> written = lower_written_type(*declaration.init->type_args[0]);
    return written.value_or(std::string());
}

std::optional<ir::Action> lower_setter_call(HookState& state, const jsx::Expr& call,
                                            const jsx::Expr& callee, ComponentNames& names) {
    const rules::Symbol* setter = state.context.analysis.find(callee.text);
    const rules::Symbol* target =
        setter != nullptr ? state_for_setter(state.context.analysis, *setter) : nullptr;
    if (setter == nullptr || setter->kind != rules::SymbolKind::StateSetter || target == nullptr) {
        return std::nullopt; // not a setter reference: the caller reports the body rule
    }
    if (call.operands.size() != 2) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "setter `" + callee.text + "` takes exactly one value", call.span, kBodyRule);
        return std::nullopt;
    }
    // ADR-066 item 3: a record-typed or list-of-record state's setter takes a record value (or a
    // list of record values), which may be an object literal, a local holding one, a spread update
    // or an array of record literals and list spreads. The declared `useState<T>` type decides.
    ir::ExprPtr value;
    if (state.context.records != nullptr && setter->statement != rules::kNoStatement) {
        const jsx::Statement& declaration = state.context.component.body[setter->statement];
        const std::string type = declared_state_type(declaration);
        std::optional<ir::ExprPtr> lowered =
            lower_record_state_setter(state, type, *call.operands[1], names);
        if (state.error) {
            return std::nullopt;
        }
        if (lowered) {
            value = std::move(*lowered);
        }
    }
    if (!value) {
        value = lower_component_expression(state, *call.operands[1], names);
    }
    if (!value) {
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = "state::" + target->name;
    action.value = std::move(value);
    return action;
}

// `r.focus()` / `r.blur()` on a `useRef` name (issue #226). The ref has no `.current`: a ref is the
// node it is attached to.
std::optional<ir::Action> lower_ref_focus(HookState& state, const jsx::Expr& call,
                                          const jsx::Expr& callee) {
    const rules::Symbol* ref = state.context.analysis.find(callee.operands[0]->text);
    if (ref == nullptr || ref->kind != rules::SymbolKind::Ref) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED", kBodyRule, call.span);
        return std::nullopt;
    }
    if (call.operands.size() != 1) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED", "`" + callee.text + "()` takes no arguments",
                  call.span, kBodyRule);
        return std::nullopt;
    }
    ir::Action action;
    action.kind = callee.text == "focus"  ? ir::ActionKind::Focus
                  : callee.text == "blur" ? ir::ActionKind::Blur
                                          : ir::ActionKind::ScrollIntoView;
    action.target = "ref::" + ref->name;
    return action;
}

// `r.scrollTo(x, y)` / `r.scrollBy(dx, dy)` on a `useRef` name (issue #1617): the coordinates are
// pure expressions like a service call's arguments; a missing axis lowers to the literal 0, so
// `scrollTo` always carries exactly two arguments (the validator requires it).
std::optional<ir::Action> lower_ref_scroll(HookState& state, const jsx::Expr& call,
                                           const jsx::Expr& callee, ComponentNames& names) {
    const rules::Symbol* ref = state.context.analysis.find(callee.operands[0]->text);
    if (ref == nullptr || ref->kind != rules::SymbolKind::Ref) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED", kBodyRule, call.span);
        return std::nullopt;
    }
    if (call.operands.size() > 3) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + callee.text + "()` takes at most two arguments", call.span, kBodyRule);
        return std::nullopt;
    }
    ir::Action action;
    action.kind = callee.text == "scrollTo" ? ir::ActionKind::ScrollTo : ir::ActionKind::ScrollBy;
    action.target = "ref::" + ref->name;
    for (std::size_t axis = 0; axis < 2; ++axis) {
        const jsx::Expr* argument =
            call.operands.size() > axis + 1 ? call.operands[axis + 1].get() : nullptr;
        if (argument == nullptr) {
            action.args.push_back(ir::make_literal(std::int64_t{0}));
            continue;
        }
        ir::ExprPtr lowered = lower_component_expression(state, *argument, names);
        if (!lowered) {
            return std::nullopt;
        }
        action.args.push_back(std::move(lowered));
    }
    return action;
}

// `onPress()` / `onChange(e)` / `onChange(value + 1)`: a call of a callback prop of the component
// (issues #286, #1069). The argument is checked against the prop's type later, by
// `check_callback_calls`, once the handler's parameter types are known.
std::optional<ir::Action> lower_callback_call(HookState& state, const jsx::Expr& call,
                                              const jsx::Expr& callee, const jsx::Expr& arrow,
                                              ComponentNames& names) {
    const rules::Symbol* prop = state.context.analysis.find(callee.text);
    if (prop == nullptr || prop->kind != rules::SymbolKind::Prop) {
        return std::nullopt;
    }
    if (call.operands.size() > 2) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "callback prop `" + callee.text + "` takes at most one argument", call.span,
                  kBodyRule);
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::CallProp;
    action.target = "prop::" + prop->name;
    if (call.operands.size() == 2) {
        const jsx::Expr* argument = call.operands[1].get();
        bool is_param = false;
        if (argument != nullptr && argument->kind == jsx::ExprKind::Identifier) {
            for (const std::string& param : arrow.params) {
                is_param = is_param || param == argument->text;
            }
        }
        if (is_param) {
            action.value = ir::make_ref(argument->text);
        } else {
            // A scalar callback (#1069) takes any pure expression; a payload-record callback only
            // takes the handler's parameter, which `check_callback_calls` enforces by prop type.
            action.value =
                argument != nullptr ? lower_component_expression(state, *argument, names) : nullptr;
            if (!action.value) {
                return std::nullopt;
            }
        }
    }
    return action;
}

//   * `if (cond) { ... } else { ... }` becomes one `If` action whose `guard` is the condition and
//     whose two lists are the branches. Nesting is an `If` inside either list, so a chain needs no
//     new kind.
//   * `const x = <PureExpr>;` is a local, inlined at each use exactly as a component-level `const`
//     is (decision 8), so it produces no action at all.
//   * an early `return;` (issue #1533) is a `Return` action: it ends the handler wherever it
//     stands, including inside a loop body, which the old list truncation could not express. A
//     `return` with a value is only meaningful in a preview body, which `lower_preview` handles
//     separately.
//   * a `break;`/`continue;` (issue #1533) is the matching jump action, valid only in a loop
//     body; `lower_jump_action` (handler_loop.cpp) owns the placement rules.
std::vector<ir::Action> lower_statements(HookState& state, const jsx::Expr& arrow,
                                         std::size_t count) {
    std::vector<ir::Action> actions;
    if (arrow.kind != jsx::ExprKind::Arrow) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "only an arrow function has inline handler actions", arrow.span);
        return actions;
    }
    ComponentNames names(state.context.analysis);
    const std::size_t task_mark = state.task_locals.size();
    for (const std::string& local : state.loop_locals) {
        names.add_local(local);
    }
    if (arrow.param_bindings.empty()) {
        for (const std::string& param : arrow.params) {
            names.add_local(param);
        }
    } else {
        for (const jsx::ParamPatternBinding& binding : arrow.param_bindings) {
            if (binding.path.empty()) {
                names.add_local(binding.local);
                continue;
            }
            std::string id = "@p" + std::to_string(binding.param);
            for (const jsx::PatternStep& step : binding.path) {
                if (step.is_index) {
                    fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                              "an inline handler parameter cannot use array destructuring",
                              arrow.span,
                              "destructure an object field, or read an index in the body");
                    return actions;
                }
                id += '.';
                id += step.field;
            }
            names.add_pattern_alias(binding.local, id);
        }
    }
    // ADR-124: an `async` handler arrow may `await`, like an async effect body; a step arrow of a
    // chain is not async, so the flag is off while its body is lowered.
    const bool outer_async = state.in_async_effect;
    state.in_async_effect = arrow.is_async;
    // Issue #1533: the same fact spelled for the jump lowering, and the loop depth resets at
    // every arrow (a nested arrow's jumps bind its own loops, never the enclosing handler's).
    const bool outer_async_handler = state.in_async_handler;
    state.in_async_handler = arrow.is_async;
    const std::size_t outer_loops = state.loop_depth;
    state.loop_depth = 0;
    struct RestoreAsync {
        HookState& state;
        bool value;
        bool handler_value;
        std::size_t loops;
        ~RestoreAsync() {
            state.in_async_effect = value;
            state.in_async_handler = handler_value;
            state.loop_depth = loops;
        }
    } restore_async{.state = state,
                    .value = outer_async,
                    .handler_value = outer_async_handler,
                    .loops = outer_loops};
    for (std::size_t i = 0; i < count; ++i) {
        const jsx::Expr* statement_ptr = arrow.operands[i].get();
        if (statement_ptr == nullptr) {
            fail_hook(state, "TESSERA_IR_MALFORMED", "a handler statement is missing", arrow.span);
            return actions;
        }
        // `if`/`else` (ADR-066 item 2).
        if (statement_ptr->kind == jsx::ExprKind::If) {
            std::optional<ir::Action> branch = lower_if_action(state, *statement_ptr, arrow, names);
            if (state.error || !branch) {
                return actions;
            }
            actions.push_back(std::move(*branch));
            continue;
        }
        // `for (const x of list) { ... }` (ADR-111 item 1).
        if (statement_ptr->kind == jsx::ExprKind::ForOf) {
            std::optional<ir::Action> loop =
                lower_for_each_action(state, *statement_ptr, arrow, names);
            if (state.error || !loop) {
                return actions;
            }
            actions.push_back(std::move(*loop));
            continue;
        }
        // `const x = <PureExpr>;` (ADR-066 item 2): a local, inlined at each use, so it contributes
        // no action. The name is registered so a later statement can read it.
        if (statement_ptr->kind == jsx::ExprKind::Const) {
            if (statement_ptr->operands.size() != 1 || !statement_ptr->operands[0]) {
                fail_hook(state, "TESSERA_IR_MALFORMED", "a handler local needs one initializer",
                          statement_ptr->span);
                return actions;
            }
            // Issue #1524: `const r = await svc.method(...)` binds the awaited value;
            // `const task = svc.method(...)` binds a lazy `Task<T>` local.
            if (lower_await_const(state, *statement_ptr, names, actions)) {
                if (state.error) {
                    return actions;
                }
                continue;
            }
            if (lower_task_const(state, *statement_ptr, names, actions)) {
                if (state.error) {
                    return actions;
                }
                continue;
            }
            // ADR-104: `const t = setTimeout(...)` is a timer start that stores its handle.
            if (lower_timer_const(state, *statement_ptr, names, actions)) {
                if (state.error) {
                    return actions;
                }
                continue;
            }
            names.add_const_local(statement_ptr->text, statement_ptr->operands[0].get(),
                                  statement_ptr->type_annotation
                                      ? lower_written_type(*statement_ptr->type_annotation)
                                      : std::nullopt);
            continue;
        }
        // Issue #1533: an early `return;` is a `Return` action wherever it stands; statements
        // after it in this list are unreachable, exactly as in TSX and in the generated C++.
        if (statement_ptr->kind == jsx::ExprKind::Return) {
            std::optional<ir::Action> early = lower_return_action(state, *statement_ptr);
            if (state.error || !early) {
                return actions;
            }
            actions.push_back(std::move(*early));
            continue;
        }
        // Issue #1533: `break;`/`continue;` in a loop body.
        if (statement_ptr->kind == jsx::ExprKind::BreakContinue) {
            std::optional<ir::Action> jump = lower_jump_action(state, *statement_ptr);
            if (state.error || !jump) {
                return actions;
            }
            actions.push_back(std::move(*jump));
            continue;
        }
        // ADR-124: `svc.m(a).then(...).catch(...)` as one `Try` over awaited steps.
        if (is_chain_call(*statement_ptr)) {
            std::optional<ir::Action> chain =
                lower_chain_action(state, *statement_ptr, arrow, names);
            if (state.error || !chain) {
                return actions;
            }
            actions.push_back(std::move(*chain));
            continue;
        }
        if (statement_ptr->kind == jsx::ExprKind::Try) {
            std::optional<ir::Action> attempt =
                lower_try_action(state, *statement_ptr, arrow, names);
            if (state.error || !attempt) {
                return actions;
            }
            actions.push_back(std::move(*attempt));
            continue;
        }
        // ADR-104 decision 2: `await sleep(ms)`, a step boundary of an async effect.
        if (statement_ptr->kind == jsx::ExprKind::Unary && statement_ptr->text == "await") {
            std::optional<ir::Action> step = lower_await_statement(state, *statement_ptr, names);
            if (!step) {
                return actions;
            }
            actions.push_back(std::move(*step));
            continue;
        }
        // Issue #1705: `condition ? call(...) : call(...)` is one `If` action, and `!guard &&
        // call(...)` is one guarded action whose guard is the negation — the two conditional forms
        // alongside the plain guard below.
        if (std::optional<ir::Action> conditional =
                lower_conditional_call(state, *statement_ptr, arrow, names);
            conditional || state.error) {
            if (!conditional) {
                return actions;
            }
            actions.push_back(std::move(*conditional));
            continue;
        }
        // `guard && call(...)`: the call runs only when the pure guard holds (issue #236).
        ir::ExprPtr guard;
        if (statement_ptr->kind == jsx::ExprKind::Binary && statement_ptr->text == "&&" &&
            statement_ptr->operands.size() == 2 && statement_ptr->operands[0] &&
            statement_ptr->operands[1]) {
            guard = lower_component_expression(state, *statement_ptr->operands[0], names);
            if (state.error || !guard) {
                return actions;
            }
            statement_ptr = statement_ptr->operands[1].get();
        }
        if (statement_ptr == nullptr || statement_ptr->kind != jsx::ExprKind::Call ||
            statement_ptr->operands.empty() || !statement_ptr->operands[0]) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED", kBodyRule,
                      statement_ptr ? statement_ptr->span : arrow.span);
            return actions;
        }
        std::optional<ir::Action> action = lower_call_action(state, *statement_ptr, arrow, names);
        if (state.error) {
            return actions;
        }
        if (!action) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED", kBodyRule, statement_ptr->span);
            return actions;
        }
        action->guard = std::move(guard);
        actions.push_back(std::move(*action));
    }
    state.task_locals.resize(task_mark);
    return actions;
}

std::vector<ir::Action> lower_actions(HookState& state, const jsx::Expr& arrow) {
    if (arrow.kind != jsx::ExprKind::Arrow) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "only an arrow function has inline handler actions", arrow.span);
        return {};
    }
    return lower_statements(state, arrow, arrow.operands.size());
}

} // namespace tessera::compiler::lowering::internal

namespace tessera::compiler::lowering {

std::optional<jsx::Diagnostic> check_callback_calls(const HookLoweringContext& context,
                                                    std::span<const ir::Param> params,
                                                    std::span<const ir::Action> actions,
                                                    jsx::Span span) {
    internal::HookState state{context, std::nullopt};
    const auto violation = [&](const std::string& message) {
        internal::fail_hook(state, "TESSERA_IR_UNSUPPORTED", message, span);
        return state.error;
    };
    // Issue #1705: a conditional call nests its callback in a branch list, so the check walks the
    // branches too; a callback prop called in a ternary arm is checked like any other call.
    const auto check_list =
        [&](auto&& self, std::span<const ir::Action> list) -> std::optional<jsx::Diagnostic> {
        for (const ir::Action& action : list) {
            if (const std::optional<jsx::Diagnostic> nested =
                    self(self, std::span<const ir::Action>(action.then_actions));
                nested) {
                return nested;
            }
            if (const std::optional<jsx::Diagnostic> nested =
                    self(self, std::span<const ir::Action>(action.else_actions));
                nested) {
                return nested;
            }
            if (action.kind != ir::ActionKind::CallProp) {
                continue;
            }
            const std::string name = action.target.substr(6);
            const ir::Prop* prop = nullptr;
            if (context.declared_props != nullptr) {
                for (const ir::Prop& candidate : *context.declared_props) {
                    if (candidate.name == name) {
                        prop = &candidate;
                    }
                }
            }
            if (prop == nullptr) {
                return violation("the type of prop `" + name +
                                 "` is not known, so it cannot be called; declare it in the props "
                                 "type as `() => void` or `(e: Record) => void`");
            }
            if (prop->type == "callback") {
                if (action.value) {
                    return violation("callback prop `" + name + "` takes no argument");
                }
                continue;
            }
            if (!ir::scalar_callback_payload(prop->type).empty()) {
                if (!action.value) {
                    return violation("callback prop `" + name + "` takes a `" +
                                     std::string(ir::scalar_callback_payload(prop->type)) +
                                     "` argument; call it with a value of that type");
                }
                continue;
            }
            if (prop->type == "children" || prop->type.rfind("optional<", 0) == 0 ||
                schema::find_type_record(prop->type) == nullptr) {
                return violation("prop `" + name + "` is not a callback");
            }
            bool matches = action.value != nullptr && action.value->kind == ir::ExprKind::Ref;
            if (matches) {
                matches = false;
                for (const ir::Param& param : params) {
                    matches =
                        matches || (param.name == action.value->id && param.type == prop->type);
                }
            }
            if (!matches) {
                return violation("callback prop `" + name + "` takes a `" + prop->type +
                                 "` payload; call it with a handler parameter of that type");
            }
        }
        return std::nullopt;
    };
    return check_list(check_list, actions);
}

HandlerActionsResult lower_handler_actions(const jsx::Expr& arrow,
                                           const HookLoweringContext& context) {
    return lower_handler_actions(arrow, context, {}, nullptr);
}

} // namespace tessera::compiler::lowering
