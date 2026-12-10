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

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

bool in_range(double value, double low, double high, bool low_inclusive) {
    return std::isfinite(value) && value <= high && (low_inclusive ? value >= low : value > low);
}

void validate_spring(ValidationContext& context, const SpringTiming& spring, const Action& action,
                     const SourceSpan& where) {
    if (action.duration_ms.has_value() || !action.easing.empty()) {
        context.report("TESSERA_IR_ANIMATION", "a spring cannot take a duration or easing", where);
    }
    if (!in_range(spring.stiffness, 0.0, 100000.0, false)) {
        context.report("TESSERA_IR_ANIMATION", "spring stiffness must be in (0, 100000]", where);
    }
    if (!in_range(spring.damping, 0.0, 10000.0, true)) {
        context.report("TESSERA_IR_ANIMATION", "spring damping must be in [0, 10000]", where);
    }
    if (!in_range(spring.mass, 0.0, 1000.0, false)) {
        context.report("TESSERA_IR_ANIMATION", "spring mass must be in (0, 1000]", where);
    }
}

// Timing options exist on `animSet` only, are meaningless when `animate` is false, and are bounded
// so a generated tween always finishes (ir-v1.md section 2.1).
void validate_animation_options(ValidationContext& context, const Action& action,
                                const SourceSpan& where) {
    const bool has_timing =
        action.duration_ms.has_value() || !action.easing.empty() || action.spring.has_value();
    if (!has_timing) {
        return;
    }
    if (action.kind != ActionKind::AnimSet) {
        context.report("TESSERA_IR_ANIMATION",
                       "only an `animSet` action takes duration, easing or spring", where);
        return;
    }
    if (!action.animate) {
        context.report("TESSERA_IR_ANIMATION",
                       "`animate: false` snaps, so it cannot take a duration, easing or spring",
                       where);
    }
    if (action.spring.has_value()) {
        validate_spring(context, *action.spring, action, where);
    }
    if (action.duration_ms.has_value() &&
        (!std::isfinite(*action.duration_ms) || *action.duration_ms < 0.0 ||
         *action.duration_ms > record_detail::kMaxAnimationMs)) {
        context.report("TESSERA_IR_ANIMATION", "duration must be 0..60000 ms", where);
    }
    if (!action.easing.empty() && !record_detail::valid_easing(action.easing)) {
        context.report("TESSERA_IR_ANIMATION",
                       "easing must be linear, ease, ease-in, ease-out, ease-in-out or "
                       "cubic-bezier(x1, y1, x2, y2) with x in [0, 1]",
                       where);
    }
}

// `onComplete` is the `handler::N` of a parameterless handler of the same component; only an
// `animSet` completes. A handler that completes into itself is allowed: the runtime bounds it.
void validate_on_complete(ValidationContext& context, const ComponentScope& scope,
                          const Action& action, const SourceSpan& where) {
    if (action.on_complete.empty()) {
        return;
    }
    if (action.kind != ActionKind::AnimSet) {
        context.report("TESSERA_IR_ANIMATION", "only an `animSet` action takes onComplete", where);
        return;
    }
    const Handler* target = nullptr;
    if (scope.component != nullptr) {
        for (const auto& handler : scope.component->handlers) {
            if (handler.id == action.on_complete) {
                target = &handler;
                break;
            }
        }
    }
    if (target == nullptr) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "onComplete `" + action.on_complete + "` is not a handler of this component",
                       where);
    } else if (!target->params.empty()) {
        context.report("TESSERA_IR_ANIMATION",
                       "onComplete handler `" + action.on_complete + "` must take no parameters",
                       where);
    }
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

} // namespace

void validate_actions(ValidationContext& context, const ComponentScope& scope,
                      const LocalNames& locals, const std::vector<Action>& actions,
                      const SourceSpan& where) {
    // Locals bound by an awaited call (`const r = await ...`) are visible to the actions after it.
    LocalNames visible = locals;
    for (const auto& action : actions) {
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
        // ADR-111 item 1: `forEach` walks a list source (a list ref, or a filter/slice of one) and
        // binds `item` for its body only. No target; the item must not shadow a handler local.
        if (action.kind == ActionKind::ForEach) {
            if (!action.target.empty() || action.item.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `forEach` action names its item and carries no target", where);
            }
            if (!action.value || !is_list_source(*action.value)) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `forEach` source must be a list reference or a `filter`/`slice` "
                               "of one",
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
            validate_actions(context, scope, inner, action.then_actions, where);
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
                               "an `await` action waits on `sleep` or a `call`", where);
            }
            if (!action.target.empty() || !action.callback.empty() || action.guard ||
                !action.result.empty()) {
                context.report("TESSERA_IR_MALFORMED", "an `await` action carries only its delay",
                               where);
            }
            require_expr(context, scope, visible, action.value.get(), where, "an await delay");
            continue;
        }
        // ADR-124 slice 6: `Promise.all/race/allSettled` over awaited service calls. Each child is
        // an awaited call (validated, and its bound result made visible, as an `Await`); where the
        // join may appear is the same rule as an `await` (`validate_async_use`).
        if (action.kind == ActionKind::Join) {
            const bool race = action.method == "race";
            if (!race && action.method != "all" && action.method != "allSettled") {
                context.report("TESSERA_IR_MALFORMED",
                               "a `join` action is `all`, `race` or `allSettled`", where);
            }
            if (!action.target.empty() || action.value || action.guard) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `join` action carries only its method, children and result",
                               where);
            }
            if (action.then_actions.size() < 2 || action.then_actions.size() > 8) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `join` has 2 to 8 children (ADR-124 decision 6)", where);
            }
            bool bound_child = false;
            bool not_a_call = false;
            bool bad_race = false;
            bool bad_void = false;
            for (const Action& child : action.then_actions) {
                not_a_call =
                    not_a_call || child.kind != ActionKind::Await || child.method != "call";
                const bool void_child = child.result_type.empty() || child.result_type == "void";
                bound_child = bound_child || !child.result.empty();
                bad_race = bad_race ||
                           (race && (!child.result.empty() ||
                                     child.result_type != action.then_actions.front().result_type));
                bad_void =
                    bad_void || (void_child && (action.method != "all" || !child.result.empty()));
            }
            if (not_a_call) {
                context.report("TESSERA_IR_MALFORMED",
                               "every child of a `join` is an awaited service call", where);
            }
            if (bad_race) {
                context.report("TESSERA_IR_MALFORMED",
                               "the children of a `race` bind nothing and share one result type",
                               where);
            }
            if (bad_void) {
                context.report("TESSERA_IR_MALFORMED",
                               "only a `join` of `all` may have a child that returns no value, and "
                               "it cannot be bound",
                               where);
            }
            if (!race && !action.result.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "only a `race` has a result of its own; `all` and `allSettled` "
                               "bind their children",
                               where);
            }
            if (bound_child && !race &&
                std::ranges::any_of(action.then_actions,
                                    [](const Action& child) { return child.result.empty(); })) {
                context.report("TESSERA_IR_MALFORMED", "a destructured `join` names every child",
                               where);
            }
            validate_actions(context, scope, visible, action.then_actions, where);
            if (!action.result.empty()) {
                if (action.result_type.empty()) {
                    context.report("TESSERA_IR_MALFORMED",
                                   "a race result `" + action.result + "` has no type", where);
                }
                visible.push_back(action.result);
            }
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
            validate_actions(context, scope, visible, action.then_actions, where);
            LocalNames in_catch = visible;
            if (!action.result.empty()) {
                in_catch.push_back(action.result);
            }
            validate_actions(context, scope, in_catch, action.catch_actions, where);
            validate_actions(context, scope, visible, action.finally_actions, where);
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
                if (action.value || !action.method.empty() || !action.callback.empty()) {
                    context.report("TESSERA_IR_MALFORMED",
                                   "a `clearTimer` action carries only its target", where);
                }
                continue;
            }
            if (action.method != "timeout" && action.method != "interval") {
                context.report("TESSERA_IR_MALFORMED",
                               "a `startTimer` action is a `timeout` or an `interval`", where);
            }
            require_expr(context, scope, visible, action.value.get(), where, "a timer delay");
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
            action.kind == ActionKind::ScrollIntoView) {
            if (!starts_with(action.target, "ref::") || scope.ids.count(action.target) == 0) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "action target `" + action.target + "` is not a ref", where);
            }
            if (action.value) {
                context.report("TESSERA_IR_MALFORMED",
                               "a `focus`, `blur` or `scrollIntoView` action carries no value",
                               where);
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
