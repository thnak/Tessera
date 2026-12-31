// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/expr.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tessera::compiler::ir {

// A typed parameter of a handler (docs/specs/ir-v1.md sections 2.1 and 6).
struct Param {
    std::string name;
    std::string type;
};

// `Focus`/`Blur` (issue #226) target a `ref::` and carry no value: they move keyboard focus to, or
// away from, the node the ref points at.
// `CallProp` (issue #286) calls a callback prop of the component itself: `target` is `prop::<name>`
// and `value` is the payload argument (absent for a payload-free `() => void` callback). A call
// through an unset callback is a no-op.
// `If` (ADR-066 item 2) is the conditional action: `guard` is the pure bool condition and the two
// lists are the branches. It is how `if`/`else` and an early `return` in a handler body lower.
// `If` (ADR-066 item 2) is the conditional action: `guard` is the pure bool condition and the two
// lists are the branches. It is how `if`/`else` and an early `return` in a handler body lower.
// `Dispatch` (ADR-066 item 4) is one `dispatch({ type: "x" })`: `target` is the reducer state's
// `state::` id and `action` the `type` literal. The generated listener indexes the state's dispatch
// table and calls the handler it names, so the component needs no new state kind.
// `CallService` (ADR-050 section 3.1 item 4, issue #177) is one `nav.push(route)` on a service the
// component requires: `target` is the requirement's `svc::<name>` id, `method` the manifest method
// and `args` its arguments in call order. The call is a side effect of a handler or an effect,
// never a value, so it has no `value`.
enum class ActionKind : std::uint8_t {
    Set,
    AnimSet,
    Focus,
    Blur,
    CallProp,
    If,
    Dispatch,
    CallService,
    // ADR-100: `e.stopPropagation()` in a scene-event handler. No target, no value; it ends the
    // event's propagation once the handler returns, so a later `guard` or `if` still decides it.
    StopPropagation,
    // ADR-104 (issue #1526): `setTimeout(cb, ms)` / `setInterval(cb, ms)` in a `useEffect` body.
    // `target` is the call site's `timer::<n>` id, `value` the pure delay in milliseconds, `method`
    // `timeout` or `interval` and `callback` the parameterless inline `handler::N` the timer runs.
    // The effect owns the timer: its cleanup, a deps change and unmount cancel it, and starting it
    // again restarts it. Valid only in a handler that is an effect's body. Issue #1611: `method`
    // `now` is the clock of `useNow(ms)`: no callback; `result` is the `float` `state::` cell
    // it writes with the host clock (`TimerHost::now_ms`) when the effect runs and then every
    // `value` ms, or only once when `value` is at most 0. `keep_alive` (ADR-104 follow-up 4, issue
    // #1526) opts the timer out of the surface hidden/occluded pause (`{ keepAlive: true }`).
    StartTimer,
    // `clearTimeout(t)` / `clearInterval(t)` on a handle the same effect stored: `target` is that
    // call site's `timer::<n>` id. No value.
    ClearTimer,
    // ADR-104 decision 2 (issue #1524): `await sleep(ms)` in the body of an async effect. `method`
    // is `sleep` and `value` the pure delay in milliseconds; there is no target. It is a step
    // boundary: the actions after it run in a later resume of the effect's task, and never run when
    // the run was cancelled meanwhile. Valid only in an async effect's handler: at its top level or
    // inside the try body of a `Try`. `await svc.method(args)` (issue #1524, the typed service
    // call) is the same kind with `method` `call`: `target` is the requirement's `svc::` id,
    // `callee` the manifest method (declared `async`) and `args` its arguments; `result` names the
    // local the awaited value is bound to (`const r = await ...`), typed `result_type`.
    Await,
    // ADR-104 decision 2 (issue #1524): `try { ... } catch (e) { ... } finally { ... }` in the body
    // of an async effect. `then_actions` is the try body, `catch_actions` the catch body (a catch
    // that only calls setters), `finally_actions` the finally body, `result` the catch variable
    // (empty for `catch {}`), and `has_catch` whether a catch clause exists. A cancelled run runs
    // none of them: cancellation is not an error and a cancelled task never calls a setter.
    Try,
    // ADR-115 (issue #1525): `save.mutate(a, b)` on a `useMutation` binding. `target` is the
    // mutation's `mut::<name>` id and `args` the argument expressions in the service method's
    // parameter order. Refused while a call is in flight; the mutation's pending, failed and error
    // state cells and its `onSuccess`/`onError` handlers follow the call.
    Mutate,
    // ADR-111 item 1: `for (const x of list) { ... }` in a handler. `value` is the list source (a
    // list ref, or a filter/slice of one), `item` the action-local name and `then_actions` the
    // body.
    ForEach,
    // `r.scrollIntoView()` on a `useRef` (ADR-110, issue #1527): `target` is the `ref::` id, no
    // value. Scrolls the ancestors of the ref's node until it is visible (`ui::scroll_into_view`);
    // a no-op while the ref holds no node.
    ScrollIntoView,
    // `r.scrollTo(x, y)` / `r.scrollBy(dx, dy)` on a `useRef` (issue #1617): `target` is the
    // `ref::` id and `args` are the two pure coordinate expressions (a missing axis is the literal
    // 0, lowered that way). The generated code calls `ui::scroll_to_programmatic` /
    // `ui::scroll_by_programmatic` on the ref's node, so `scroll-behavior` and reduced motion weigh
    // in exactly as for a developer-C++ scroll; a no-op while the ref holds no node.
    ScrollTo,
    ScrollBy,
    // `e.preventDefault()` in a scene-event handler (issue #1327). No target, no value, like
    // `StopPropagation`; it ends the dispatch with the event's default action suppressed (the
    // default text context menu, the wheel scroll), which the adapter reads back onto the scene
    // event exactly like a stop-propagation request.
    PreventDefault,
    // ADR-124 slice 6 (issue #1571): `await Promise.all([a(), b()])`, `Promise.race`,
    // `Promise.allSettled` over a literal array of 2 to 8 awaited service calls. `method` is `all`,
    // `race` or `allSettled`; `then_actions` are the children, each an `Await` of a service call
    // (`method` `call`) started together with the run's token. The join is ONE step of the handler
    // task. For `all` and `allSettled` a child's `result` names the local its value is bound to
    // (the destructured tuple member; for `allSettled` the local is the record `{ ok, value, error
    // }` and `result_type` stays the value type); for `race` the join's own `result` and
    // `result_type` name the winner's value and every child's `result` is empty. `idempotent`:
    // every child method is. Valid where an `Await` is.
    Join,
    // `overlay.focusFirst()` in a handler (the `focus="first"` Overlay policy): `target` is the
    // Overlay node's `node::N` id and there is no value. The generated code calls the binding's
    // `focus_first` through the component's FocusManager, moving focus to the first focusable
    // node of the popup content; before the entry mounts the host keeps the request pending and
    // its per-frame `apply_focus` resolves it after layout. Unlike `Focus` the target is a popup,
    // not a ref, so no node needs to exist yet when the handler runs.
    OverlayFocusFirst,
    // Issue #1533: `break;` / `continue;` in a handler `for...of` body. No target, no value; a
    // `guard` is permitted (the guarded form lowers to the jump with the guard, never to a
    // statement the jump merely skips). Valid only in a `ForEach` body, at any `If` depth inside
    // it, never inside a `Try` (a jump crossing a `try` boundary would strand the finally),
    // never in an async handler or effect; `TESSERA_IR_MALFORMED` otherwise. The evaluator
    // propagates the jump as a control signal `run_for_each` consumes; generated C++ is the real
    // `break;`/`continue;` of the generated `for`. Appended last: enumerators are never renumbered.
    Break,
    Continue,
    // Issue #1533: a bare `return;` in a handler body. No target, no value, no guard. Valid at
    // the top level of a sync handler or in an `If`/`ForEach` body inside one, never in a `Try`
    // and never in an async handler or effect (`TESSERA_IR_MALFORMED` otherwise); a `return` with
    // a value stays the preview body's final return and never reaches this kind. Generated C++
    // jumps to the handler trailer label so the post-body work (effect flush, schedule) still
    // runs exactly once, which an early C++ `return;` would skip.
    Return,
    // Issue #1612: call a handler carried by a static context (`nav(href)` or `ctx.nav(href)`).
    // `target` is `env::<name>` or `env::<name>.<field>` and `args` the pure argument expressions
    // in signature order. The handler is resolved at compile time; no function value is stored.
    CallContext,
    // Issue #1524: `const task = svc.asyncMethod(args)` in an async effect or handler binds a
    // lazy `runtime::Task<T>` local. `target` is the requirement's `svc::` id, `callee` the
    // manifest method (declared `async`), `args` its arguments, `result` the local name (the
    // `Task<T>` C++ local), and `result_type` the manifest return type. It is not a step; a
    // following `Await` with `method` `task` names the local in `target` and awaits it once.
    CreateTask,
    // ADR-151: `startViewTransition(() => { ...setters... }, { effect, origin, duration, easing,
    // reducedMotion })` in a handler. `then_actions` is the update, which the host runs at the
    // transition's tick boundary (or at once when no host animates). `method` is the effect id
    // (`crossfade`, `circle-reveal`, `wipe`, `slide`; empty is the spec default), `target` the
    // origin (`pointer` or `center`; empty is the default), `duration_ms` and `easing` as for a
    // set, and `callee` the reduced-motion choice (`skip` or `crossfade`; empty is `skip`). The
    // update may not hold a jump or a `return`: it runs inside a closure.
    ViewTransition,
    // ADR-165: `items.append(v)` / `items.remove(i)` / `items.insert(i, v)` on a field array.
    // `target` is `array::<name>`, `method` is `append`, `remove` or `insert`; `args` is the
    // index (`remove`, `insert`) followed by one string value per column of the new row
    // (`append`, `insert`; none seeds the columns' initial values). No value. Appended last.
    FieldArray
};

// The spring driver of `v.set(x, { spring })`: an alternative to `duration`/`easing`. The defaults
// are the runtime's (`SpringConfig`: stiffness 180, damping 20, mass 1).
struct SpringTiming {
    double stiffness = 180.0;
    double damping = 20.0;
    double mass = 1.0;

    friend bool operator==(const SpringTiming&, const SpringTiming&) = default;
};

// One step of an inline handler or of a preview body.
struct Action {
    ActionKind kind = ActionKind::Set;
    // The fields an initializer spells in order: `{kind, target, value, animate}`. Every field
    // *after* `animate` has a default member initializer, so a positional init may stop at
    // `value` or `animate` and stay `-Wmissing-field-initializers`-free on GCC and Clang. A new
    // field therefore belongs after `animate`, with a default — a bare `std::string action;` here
    // is enough to warn and fail the Linux lanes, which is how this field first broke two of them.
    std::string target; // state::x or anim::x
    ExprPtr value;
    bool animate = true; // AnimSet only
    // ADR-066 item 4: the `type` literal of a `dispatch({ type: "x" })` (Dispatch only). Empty for
    // every other kind, and for a dispatch that carries no literal `type`, which the validator
    // rejects because the dispatch table is keyed by it.
    std::string action{};
    std::optional<double> duration_ms{};
    std::string easing{}; // CSS easing text, empty when absent
    // AnimSet only, exclusive with `duration_ms`/`easing` and with `animate: false`.
    std::optional<SpringTiming> spring{};
    // AnimSet only: the `handler::N` (an inline setter handler without parameters) that runs once
    // the value reaches this set's target. Empty means no callback. A later set drops it.
    std::string on_complete{};
    // Last so the positional `{kind, target, value, animate}` initializers keep working. A pure
    // bool expression: the action runs only when it holds (`e.key === "Escape" &&
    // setOpen(false)`, issue #236). Null means unconditional.
    ExprPtr guard{};
    // ADR-067 item 4: `startTransition(() => setQuery(q))` lowers to the same actions plus this
    // mark. The generated handler starts a transition under the resource's current epoch before it
    // assigns, so `isPending` is true while the change's fetch is in flight. Off by default: an
    // action without the mark is byte-identical to the IR before it.
    bool transition = false;
    // ADR-066 item 2: the branches of an `If` action. `then_actions` always runs when `guard`
    // holds; `else_actions` runs when it does not and is empty for a bare `if`. Both are lists
    // rather than single actions so a branch may hold several statements, and nesting is an `If`
    // inside either list. Empty for every other kind, so an action without them is byte-identical
    // to the IR before this field existed.
    std::vector<Action> then_actions{};
    std::vector<Action> else_actions{};
    // `CallService`: the manifest method name and the argument expressions; `StartTimer`: `timeout`
    // or `interval` in `method`. Empty for every other kind, so an action without them is
    // byte-identical to the IR before they existed.
    std::string method{};
    std::vector<ExprPtr> args{};
    // `StartTimer` only: the `handler::N` the timer runs. Empty for every other kind.
    std::string callback{};
    // `Await` of a service call (`method` `call`) or `CreateTask`: the manifest method name. Empty
    // otherwise.
    std::string callee{};
    // `Await` of a service call: the local the value is bound to, or empty when it is not bound.
    // `Try`: the catch variable (a string, the error text), or empty. `CreateTask`: the name of
    // the `Task<T>` local. The name is the TSX one and is the C++ local's name too.
    std::string result{};
    // `Await` of a service call: the IR type of the awaited value (the manifest's `returns`).
    // `CreateTask`: the manifest return type of the `Task<T>` local.
    std::string result_type{};
    // `Try` only: the catch body and the finally body, and whether a catch clause was written
    // (a `try` with only `finally` hands an error to the host after the finally ran).
    std::vector<Action> catch_actions{};
    std::vector<Action> finally_actions{};
    bool has_catch = false;
    // `Await` of a service call, `Join`: the manifest method is declared `"idempotent": true`
    // (ADR-124 decision 12). A handler whose awaits are all idempotent is replaced by a new run
    // (latest wins); otherwise a second start while it runs is ignored. False is the default and is
    // not written.
    bool idempotent = false;
    // `ForEach`: the loop item name. `Set` of a state cell: the parameter of a functional updater
    // (`setN(v => v + 1)`), a local of `value` that holds the cell's latest pending value rather
    // than the rendered one (state-updates-v1). Empty for every other kind.
    std::string item{};
    // `StartTimer` only: the timer keeps running while its surface is hidden/occluded (ADR-104
    // follow-up 4, issue #1526: the `{ keepAlive: true }` option). False is the default and is
    // not written to JSON, so every timer without the option is byte-identical to the IR before
    // it.
    bool keep_alive = false;
    // `StartTimer` with a callback only: the timer runs the callback of the latest render instead
    // of the one that armed it (`useInterval` / `useTimeout`, state-updates-v1 section 4). False is
    // the default, a plain `setInterval` / `setTimeout` closure, and is not written to JSON.
    bool latest_callback = false;
    // `Await` of method `fetch` (ADR-075): the request header names; their values are the last
    // `headers.size()` entries of `args`, after the URL parts. Empty for every other action.
    std::vector<std::string> headers{};
};

// Calls `visit(list)` for each nested action list of `action`: the branches of an `If` and the
// three bodies of a `Try`. One place, so a walker cannot forget a list.
template<typename Visitor> void for_each_child_list(const Action& action, Visitor&& visit) {
    visit(action.then_actions);
    visit(action.else_actions);
    visit(action.catch_actions);
    visit(action.finally_actions);
}

// ADR-124: whether a handler's actions hold an `await` step at any depth, which makes the handler a
// task (an async handler or a chain) rather than a function.
[[nodiscard]] inline bool contains_async_step(const std::vector<Action>& actions) {
    for (const Action& action : actions) {
        if (action.kind == ActionKind::Await) {
            return true;
        }
        bool nested = false;
        for_each_child_list(action, [&](const std::vector<Action>& list) {
            nested = nested || contains_async_step(list);
        });
        if (nested) {
            return true;
        }
    }
    return false;
}

// ADR-075: whether a handler's actions hold a `fetch` step at any depth.
[[nodiscard]] inline bool contains_fetch(const std::vector<Action>& actions) {
    for (const Action& action : actions) {
        if (action.kind == ActionKind::Await && action.method == "fetch") {
            return true;
        }
        bool nested = false;
        for_each_child_list(action, [&](const std::vector<Action>& list) {
            nested = nested || contains_fetch(list);
        });
        if (nested) {
            return true;
        }
    }
    return false;
}

// ADR-124 decision 12: whether a new start of a task with this body replaces the run in flight
// (every awaited call is idempotent) or is ignored while it runs.
[[nodiscard]] inline bool replaces_running_run(const std::vector<Action>& actions) {
    for (const Action& action : actions) {
        if (action.kind == ActionKind::Await && action.method != "sleep" && !action.idempotent) {
            return false;
        }
        bool replaces = true;
        for_each_child_list(action, [&](const std::vector<Action>& list) {
            replaces = replaces && replaces_running_run(list);
        });
        if (!replaces) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::compiler::ir
