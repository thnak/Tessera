// SPDX-License-Identifier: MIT

// Action validation (docs/specs/ir-v1.md section 2.1): one action's side effect, its guard, and the
// animation timing options it may carry. Split out of `validate_expr.cpp`, which had grown past the
// 500-line hard limit; the subject is the action, not the expression it assigns.
//
// The ADR-066 additions live here because they are all action *kinds*: `If` (item 2) is a
// conditional action with two branch lists, and `Dispatch` (item 4) names a reducer state and an
// action `type` the state's dispatch table must list.

#include "validate_internal.hpp"
#include "validate_record_detail.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::ir {
namespace {

using record_detail::find_declared_type;
using record_detail::find_member;
using record_detail::innermost_type;

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

// ADR-066 item 4: whether `action` is one of the `type` literals `state_id`'s reducer handles.
bool has_dispatch_case(const ComponentScope& scope, const std::string& state_id,
                       const std::string& action) {
    const auto table = scope.dispatch.find(state_id);
    if (table == scope.dispatch.end()) {
        // Not a reducer state; the caller reports that, so this answers "no" without a second
        // diagnostic.
        return true;
    }
    return table->second.count(action) != 0;
}

// Issue #1611: a `startTimer` of method `now` (`useNow`) names the float state cell it writes in
// `result` and has no callback.
void validate_clock_timer(ValidationContext& context, const ComponentScope& scope,
                          const Action& action, const SourceSpan& where) {
    if (!action.callback.empty()) {
        context.report("TESSERA_IR_MALFORMED", "a `now` timer runs no callback", where);
    }
    const State* cell = nullptr;
    if (scope.component != nullptr) {
        for (const State& state : scope.component->state) {
            if (state.id == action.result) {
                cell = &state;
            }
        }
    }
    if (cell == nullptr) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "the `now` timer writes `" + action.result + "`, which is not a state cell",
                       where);
    } else if (!is_floating_type(cell->type)) {
        context.report("TESSERA_IR_MALFORMED",
                       "the `now` timer writes milliseconds into `" + action.result +
                           "`, which must be a `float` state cell",
                       where);
    }
}

} // namespace

namespace {

// Issue #1533: a loop jump or an early return. Placement is the whole rule: a `break`/`continue`
// needs an enclosing `ForEach` (the validator's `jump_loop_depth`, threaded at 0 per handler),
// no jump may sit inside a `Try` (it would strand the finally, and the async emitter cannot
// split a step at a jump), and no jump may sit in an async handler or effect (the step splitter
// owns those bodies). A `return` additionally carries no guard.
void validate_jump(ValidationContext& context, const Action& action, const SourceSpan& where) {
    const char* word = action.kind == ActionKind::Break      ? "`break`"
                       : action.kind == ActionKind::Continue ? "`continue`"
                                                             : "`return`";
    if (!action.target.empty() || action.value) {
        context.report("TESSERA_IR_MALFORMED",
                       std::string(word) + " action carries no target and no value", where);
    }
    if (action.kind == ActionKind::Return && action.guard) {
        context.report("TESSERA_IR_MALFORMED", "a `return` action carries no guard", where);
    }
    if (action.kind != ActionKind::Return && context.jump_loop_depth == 0) {
        context.report("TESSERA_IR_MALFORMED",
                       std::string(word) + " is only valid inside a `forEach` body", where);
    }
    if (context.jump_in_try) {
        context.report("TESSERA_IR_MALFORMED",
                       std::string(word) +
                           " is not supported inside a `try`: it would cross the try boundary",
                       where);
    }
    if (context.jump_async) {
        context.report("TESSERA_IR_MALFORMED",
                       std::string(word) +
                           " is not supported in an async handler or effect: a step boundary "
                           "owns the body",
                       where);
    }
}

} // namespace

void validate_actions(ValidationContext& context, const ComponentScope& scope,
                      const LocalNames& locals, const std::vector<Action>& actions,
                      const SourceSpan& where) {
    // Locals bound by an awaited call (`const r = await ...`) are visible to the actions after it.
    LocalNames visible = locals;
    for (const auto& action : actions) {
        // Issue #1533: loop jumps and the early return, placed by `validate_jump` above.
        if (action.kind == ActionKind::Break || action.kind == ActionKind::Continue ||
            action.kind == ActionKind::Return) {
            validate_jump(context, action, where);
            continue;
        }
        if (action.guard) {
            require_expr(context, scope, visible, action.guard.get(), where, "an action guard");
        }
        // ADR-066 item 2: an `If` action carries no target and no value; its `guard` is the
        // condition and its two lists are the branches, validated by the same rules (so a nested
        // `If` is checked the same way). An `If` with no guard has no condition to test.
        if (action.kind == ActionKind::If) {
            if (!action.guard) {
                context.report("TESSERA_IR_MALFORMED", "an `if` action needs a condition", where);
            }
            if (!action.target.empty() || action.value) {
                context.report("TESSERA_IR_MALFORMED",
                               "an `if` action carries no target and no value", where);
            }
            validate_actions(context, scope, visible, action.then_actions, where);
            validate_actions(context, scope, visible, action.else_actions, where);
            continue;
        }
        // ADR-151: `startViewTransition` carries its update as `then_actions`. The update runs in a
        // closure the host calls later, so it holds no jump and no early return, and no await.
        if (action.kind == ActionKind::ViewTransition) {
            const bool known_effect = action.method.empty() || action.method == "crossfade" ||
                                      action.method == "circle-reveal" || action.method == "wipe" ||
                                      action.method == "slide";
            const bool known_origin =
                action.target.empty() || action.target == "pointer" || action.target == "center";
            const bool known_reduced =
                action.callee.empty() || action.callee == "skip" || action.callee == "crossfade";
            if (!known_effect || !known_origin || !known_reduced || action.value ||
                !action.args.empty() || !action.callback.empty() || !action.else_actions.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `viewTransition` action names a built-in effect, an origin of "
                               "`pointer` or `center`, and a reduced-motion choice of `skip` or "
                               "`crossfade`, and carries only its update",
                               where);
            }
            if (action.duration_ms && !(*action.duration_ms >= 0.0)) {
                context.report(
                    "TESSERA_IR_MALFORMED",
                    "a `viewTransition` duration is a number of milliseconds, at least 0", where);
            }
            if (action.then_actions.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `viewTransition` needs an update with at least one action",
                               where);
            }
            const bool outer_jump_async = context.jump_async;
            context.jump_async =
                true; // the update is a closure: a jump or a return cannot cross it
            validate_actions(context, scope, visible, action.then_actions, where);
            context.jump_async = outer_jump_async;
            continue;
        }
        // ADR-111 item 1: `forEach` walks a list source (a list ref, or a filter/slice of one) and
        // binds `item` for its body only. No target; the item must not shadow a handler local.
        if (action.kind == ActionKind::ForEach) {
            if (!action.target.empty() || action.item.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `forEach` action names its item and carries no target", where);
            }
            if (!action.value || !is_list_source(*action.value)) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `forEach` source must be a list reference or a `filter`/`slice`/"
                               "`sort`/`map` chain, a spread, a Set or `Object.keys` of one",
                               where);
            } else {
                require_expr(context, scope, locals, action.value.get(), where, "a loop source");
            }
            if (std::find(locals.begin(), locals.end(), action.item) != locals.end()) {
                context.report("TESSERA_IR_MALFORMED",
                               "loop item `" + action.item + "` shadows a name already in scope",
                               where);
            }
            LocalNames inner = locals;
            inner.push_back(action.item);
            // Issue #1533: the body is one loop deeper for jump placement.
            const std::size_t outer_depth = context.jump_loop_depth;
            ++context.jump_loop_depth;
            validate_actions(context, scope, inner, action.then_actions, where);
            context.jump_loop_depth = outer_depth;
            continue;
        }
        // ADR-066 item 4: a `dispatch({ type: "x" })` names a reducer state and one of the `type`
        // literals in its dispatch table. The table is the authority, so a literal it does not list
        // is unresolved rather than silently a no-op.
        if (action.kind == ActionKind::Dispatch) {
            if (!starts_with(action.target, "state::") || scope.ids.count(action.target) == 0) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "dispatch target `" + action.target + "` is not a state variable",
                               where);
                continue;
            }
            if (action.action.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "a dispatch needs the action's `type` literal", where);
                continue;
            }
            if (action.value) {
                context.report("TESSERA_IR_MALFORMED",
                               "a dispatch in the limited form carries no value", where);
            }
            const std::string& state_id = action.target;
            if (scope.dispatch.count(state_id) == 0) {
                context.report(
                    "TESSERA_IR_UNRESOLVED",
                    "`" + state_id + "` is not a `useReducer` state, so it has no dispatch", where);
            } else if (!has_dispatch_case(scope, state_id, action.action)) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "action `" + action.action + "` is not a case of `" + state_id +
                                   "`'s reducer",
                               where);
            }
            continue;
        }
        // ADR-100: `e.stopPropagation()` has no target and no value; its guard was checked above.
        if (action.kind == ActionKind::StopPropagation) {
            if (!action.target.empty() || action.value) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `stopPropagation` action carries no target and no value", where);
            }
            continue;
        }
        // ADR-104 decision 2: `await sleep(ms)` and (issue #1524) `await svc.method(args)`. Where
        // it may appear (the top level of an async effect's handler or the try body of a `Try`)
        // is checked per component by `validate_async_use`.
        if (action.kind == ActionKind::Await) {
            // Issue #1524: `await task_local`, checked with the task scope in validate_task.cpp.
            if (action.method == "task") {
                validate_await_task(context, action, visible, where);
                continue;
            }
            if (action.method == "call") {
                if (!starts_with(action.target, "svc::") || scope.ids.count(action.target) == 0) {
                    context.report(
                        "TESSERA_IR_UNRESOLVED",
                        "await target `" + action.target + "` is not a service requirement", where);
                }
                if (action.callee.empty() || action.value || !action.callback.empty()) {
                    context.report("TESSERA_IR_MALFORMED",
                                   "an awaited service call names its method and carries only "
                                   "arguments",
                                   where);
                }
                for (const ExprPtr& arg : action.args) {
                    require_expr(context, scope, visible, arg.get(), where,
                                 "an awaited call argument");
                }
                if (!action.result.empty()) {
                    if (action.result_type.empty()) {
                        context.report("TESSERA_IR_MALFORMED",
                                       "an awaited result `" + action.result + "` has no type",
                                       where);
                    }
                    visible.push_back(action.result);
                }
                continue;
            }
            if (action.method != "sleep") {
                context.report("TESSERA_IR_MALFORMED",
                               "an `await` action waits on `sleep`, `call` or `task`", where);
            }
            if (!action.target.empty() || !action.callback.empty() || action.guard ||
                !action.result.empty()) {
                context.report("TESSERA_IR_MALFORMED", "an `await` action carries only its delay",
                               where);
            }
            require_expr(context, scope, visible, action.value.get(), where, "an await delay");
            continue;
        }
        // Issue #1524: `const task = svc.method(args)` creates one lazy `Task<T>` local
        // (validate_task.cpp checks the shape; validate_async_use checks use and placement).
        if (action.kind == ActionKind::CreateTask) {
            validate_create_task(context, scope, visible, action, where);
            continue;
        }
        // ADR-124 slice 6: `Promise.all/race/allSettled` over awaited calls (validate_join.cpp).
        if (action.kind == ActionKind::Join) {
            validate_join(context, scope, visible, action, where);
            continue;
        }
        // Issue #1524: `try`/`catch`/`finally`. The catch variable is a string local of the catch
        // body only; a result bound in the try body is not visible outside it.
        if (action.kind == ActionKind::Try) {
            if (!action.target.empty() || action.value || action.guard) {
                context.report("TESSERA_IR_MALFORMED", "a `try` action carries only its bodies",
                               where);
            }
            if (!action.has_catch && (!action.result.empty() || !action.catch_actions.empty())) {
                context.report("TESSERA_IR_MALFORMED", "a `try` without a catch has no catch body",
                               where);
            }
            if (!action.has_catch && action.finally_actions.empty()) {
                context.report("TESSERA_IR_MALFORMED", "a `try` needs a catch or a finally", where);
            }
            // Issue #1533: no jump crosses a `try` boundary, in any of its three bodies.
            const bool outer_try = context.jump_in_try;
            context.jump_in_try = true;
            validate_actions(context, scope, visible, action.then_actions, where);
            LocalNames in_catch = visible;
            if (!action.result.empty()) {
                in_catch.push_back(action.result);
            }
            validate_actions(context, scope, in_catch, action.catch_actions, where);
            validate_actions(context, scope, visible, action.finally_actions, where);
            context.jump_in_try = outer_try;
            continue;
        }
        // ADR-104: timers. The ids are call sites (`timer::<n>`), not declared cells, so there is
        // no scope table to resolve them against; the callback is the one reference, and it must be
        // a parameterless handler of this component. A `clearTimer` must name a call site that some
        // `startTimer` of the component declares, which `validate_timer_use` checks per component.
        if (action.kind == ActionKind::StartTimer || action.kind == ActionKind::ClearTimer) {
            if (!starts_with(action.target, "timer::") || action.target.size() == 7) {
                context.report("TESSERA_IR_MALFORMED",
                               "a timer action names a `timer::<n>` call site", where);
            }
            if (action.kind == ActionKind::ClearTimer) {
                if (action.value || !action.method.empty() || !action.callback.empty() ||
                    action.keep_alive) {
                    context.report("TESSERA_IR_MALFORMED",
                                   "a `clearTimer` action carries only its target", where);
                }
                continue;
            }
            if (action.method != "timeout" && action.method != "interval" &&
                action.method != "now") {
                context.report("TESSERA_IR_MALFORMED",
                               "a `startTimer` action is a `timeout`, an `interval` or a `now`",
                               where);
            }
            require_expr(context, scope, visible, action.value.get(), where, "a timer delay");
            // Issue #1611: the `now` clock of `useNow` writes the host clock into a float state
            // cell (its `result`) and runs no handler.
            if (action.method == "now") {
                validate_clock_timer(context, scope, action, where);
                continue;
            }
            const Handler* callback = nullptr;
            if (scope.component != nullptr) {
                for (const auto& handler : scope.component->handlers) {
                    if (handler.id == action.callback) {
                        callback = &handler;
                        break;
                    }
                }
            }
            if (callback == nullptr || !starts_with(action.callback, "handler::")) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "timer callback `" + action.callback +
                                   "` is not an inline handler of this component",
                               where);
            } else if (!callback->params.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "timer callback `" + action.callback + "` must take no parameters",
                               where);
            }
            continue;
        }
        if (action.kind == ActionKind::Focus || action.kind == ActionKind::Blur ||
            action.kind == ActionKind::ScrollIntoView ||
            action.kind == ActionKind::PreventDefault ||
            action.kind == ActionKind::OverlayFocusFirst) {
            if (action.kind != ActionKind::PreventDefault &&
                action.kind != ActionKind::OverlayFocusFirst &&
                (!starts_with(action.target, "ref::") || scope.ids.count(action.target) == 0)) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "action target `" + action.target + "` is not a ref", where);
            }
            if (action.value || !action.args.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `focus`, `blur`, `scrollIntoView`, `preventDefault` or "
                               "`focusFirst` action carries no value",
                               where);
            }
            continue;
        }
        // Issue #1617: `r.scrollTo(x, y)` / `r.scrollBy(dx, dy)` name a ref and two pure
        // coordinate expressions, like a service call's arguments.
        if (action.kind == ActionKind::ScrollTo || action.kind == ActionKind::ScrollBy) {
            if (!starts_with(action.target, "ref::") || scope.ids.count(action.target) == 0) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "action target `" + action.target + "` is not a ref", where);
            }
            if (action.value || action.args.size() != 2) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `scrollTo`/`scrollBy` action carries exactly two arguments",
                               where);
            }
            for (const ExprPtr& arg : action.args) {
                require_expr(context, scope, visible, arg.get(), where, "a scroll argument");
            }
            continue;
        }
        // ADR-050 section 3.1 item 4: a service call names one of the component's own requirements
        // and a method, and its arguments are pure expressions like any action value. The manifest
        // is the front end's input, so the IR checks only what the IR can know: the requirement
        // exists and the call is well formed.
        if (action.kind == ActionKind::CallService) {
            if (!starts_with(action.target, "svc::") || scope.ids.count(action.target) == 0) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "action target `" + action.target + "` is not a service requirement",
                               where);
            }
            if (action.method.empty()) {
                context.report("TESSERA_IR_MALFORMED", "a service call needs a method name", where);
            }
            if (action.value) {
                context.report("TESSERA_IR_MALFORMED", "a service call carries no value", where);
            }
            for (const ExprPtr& arg : action.args) {
                require_expr(context, scope, visible, arg.get(), where, "a service call argument");
            }
            continue;
        }
        // ADR-115: `save.mutate(a, b)`. The target is a declared `mut::` id and the arguments are
        // the service method's parameters, in order; the mutation entry itself is checked by
        // `validate_mutations`.
        if (action.kind == ActionKind::Mutate) {
            const Mutation* mutation = nullptr;
            if (scope.component != nullptr) {
                for (const Mutation& candidate : scope.component->mutations) {
                    if (candidate.id == action.target) {
                        mutation = &candidate;
                    }
                }
            }
            if (mutation == nullptr) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "action target `" + action.target + "` is not a mutation", where);
            } else if (action.args.size() != mutation->params.size()) {
                context.report("TESSERA_IR_MALFORMED",
                               "`mutate` on `" + action.target + "` takes " +
                                   std::to_string(mutation->params.size()) + " argument(s), not " +
                                   std::to_string(action.args.size()),
                               where);
            }
            if (action.value || !action.method.empty() || !action.callback.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `mutate` action carries only its target and arguments", where);
            }
            for (const ExprPtr& arg : action.args) {
                require_expr(context, scope, locals, arg.get(), where, "a mutate argument");
            }
            continue;
        }
        if (action.kind == ActionKind::CallContext) {
            validate_call_context(context, scope, visible, action, where);
            continue;
        }
        if (action.kind == ActionKind::CallProp) {
            const bool is_prop = starts_with(action.target, "prop::") &&
                                 scope.props.count(action.target.substr(6)) != 0;
            if (!is_prop) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "action target `" + action.target + "` is not a callback prop",
                               where);
            } else if (action.value) {
                require_expr(context, scope, visible, action.value.get(), where,
                             "a callback argument");
            }
            continue;
        }
        // #1236: `setTheme(value)` on a writable environment hook is a `set` on `env::<name>`. The
        // target must be a declared, writable environment (a read-only hook like `useTheme` is
        // host-owned and has no setter); the value is a pure string expression.
        if (action.kind == ActionKind::Set && starts_with(action.target, "env::")) {
            if (scope.writable_environment.count(action.target) == 0) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "action target `" + action.target +
                                   "` is not a writable environment value",
                               where);
            }
            require_expr(context, scope, visible, action.value.get(), where,
                         "an environment value");
            continue;
        }
        const char* prefix = action.kind == ActionKind::Set ? "state::" : "anim::";
        if (!starts_with(action.target, prefix) || scope.ids.count(action.target) == 0) {
            context.report(
                "TESSERA_IR_UNRESOLVED",
                "action target `" + action.target + "` is not a " +
                    (action.kind == ActionKind::Set ? "state variable" : "animated value"),
                where);
        }
        // ADR-066 item 4: a `set` whose target is a record-typed state takes a record value, which
        // is the fourth position section 4.3 allows. A reducer case lowers to exactly that â€” one
        // `set` of the state cell to the record the case returned â€” so without this the generated
        // handler for a case could not be written.
        const auto declared = scope.declared_types.find(action.target);
        const bool record_target =
            action.kind == ActionKind::Set && declared != scope.declared_types.end() &&
            record_detail::find_declared_type(
                context, record_detail::innermost_type(declared->second)) != nullptr;
        require_expr(context, scope, visible, action.value.get(), where, "an action value",
                     record_target);
        validate_animation_options(context, action, where);
        validate_on_complete(context, scope, action, where);
        // ADR-067 item 4: only a state setter can be a transition. A transition mark on an
        // animated set would promise a pending UI for a change that never fetches.
        if (action.transition && action.kind != ActionKind::Set) {
            context.report("TESSERA_IR_TRANSITION",
                           "a transition mark is only valid on a state setter", where);
        }
    }
}

} // namespace tessera::compiler::ir
