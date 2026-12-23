// SPDX-License-Identifier: MIT

#pragma once

#include "hook_lowering_internal.hpp"

#include <optional>
#include <vector>

// Internal seam of the handler-body statement forms (ADR-066 item 2). Not installed; only
// src/compiler/lowering includes it.
namespace tessera::compiler::lowering::internal {

// The four call forms a handler body may hold, defined in `handler_actions.cpp`. They are declared
// here because the control-flow walk in `handler_control.cpp` reaches them through
// `lower_call_action`, and a branch accepts exactly the calls the body does.
[[nodiscard]] std::optional<ir::Action> lower_setter_call(HookState& state, const jsx::Expr& call,
                                                          const jsx::Expr& callee,
                                                          ComponentNames& names);
[[nodiscard]] std::optional<ir::Action> lower_animated_set(HookState& state, const jsx::Expr& call,
                                                           const jsx::Expr& callee,
                                                           ComponentNames& names);
[[nodiscard]] std::optional<ir::Action> lower_ref_focus(HookState& state, const jsx::Expr& call,
                                                        const jsx::Expr& callee);
// Issue #1617: `r.scrollTo(x, y)` / `r.scrollBy(dx, dy)` on a `useRef` name; the coordinates are
// pure expressions carried in the action's `args`.
[[nodiscard]] std::optional<ir::Action> lower_ref_scroll(HookState& state, const jsx::Expr& call,
                                                         const jsx::Expr& callee,
                                                         ComponentNames& names);
[[nodiscard]] std::optional<ir::Action> lower_callback_call(HookState& state, const jsx::Expr& call,
                                                            const jsx::Expr& callee,
                                                            const jsx::Expr& arrow,
                                                            ComponentNames& names);
// ADR-066 item 4: `dispatch({ type: "x" })`. The one argument is an object literal whose `type` is
// a string literal, because that is the dispatch table's key; anything else is refused rather than
// guessed at.
[[nodiscard]] std::optional<ir::Action> lower_dispatch_call(HookState& state, const jsx::Expr& call,
                                                            const jsx::Expr& callee);

// ADR-067 item 4: `startTransition(() => setX(v))` as the setter's `set` action with the transition
// mark. Null without an error when the callee is not a `startTransition`, so the caller tries the
// other forms.
[[nodiscard]] std::optional<ir::Action> lower_transition_call(HookState& state,
                                                              const jsx::Expr& call,
                                                              const jsx::Expr& callee,
                                                              ComponentNames& names);

// ADR-151: `startViewTransition(update, options?)` as a `viewTransition` action holding the update.
// Null without an error when the callee is not that global, so the caller tries the other forms.
[[nodiscard]] bool is_view_transition_start_name(const HookState& state, std::string_view name);
[[nodiscard]] std::optional<ir::Action> lower_view_transition_call(HookState& state,
                                                                   const jsx::Expr& call,
                                                                   const jsx::Expr& callee,
                                                                   ComponentNames& names);

// ADR-050 section 3.1 item 4: `nav.push(route)` on a `useService` binding, as a `callService`
// action. Null without an error when the receiver is not a service, so the caller tries the other
// forms.
[[nodiscard]] std::optional<ir::Action> lower_service_call(HookState& state, const jsx::Expr& call,
                                                           const jsx::Expr& callee,
                                                           ComponentNames& names);

// ADR-115: `save.mutate(a, b)` on a `useMutation` binding, as a `mutate` action. Null without an
// error when the receiver is not a mutation, so the caller tries the other forms.
[[nodiscard]] std::optional<ir::Action> lower_mutate_call(HookState& state, const jsx::Expr& call,
                                                          const jsx::Expr& callee,
                                                          ComponentNames& names);

// ADR-104: timers in an effect body. `is_timer_start_name` is true for the global `setTimeout` /
// `setInterval` (a component symbol of the same name shadows it); `lower_timer_start` lowers one
// such call to a `startTimer`; `lower_timer_call` also handles `clearTimeout` / `clearInterval`
// and is null without an error for any other callee.
[[nodiscard]] bool is_timer_start_name(const HookState& state, std::string_view name);
[[nodiscard]] std::optional<ir::Action> lower_timer_start(HookState& state, const jsx::Expr& call,
                                                          ComponentNames& names);
[[nodiscard]] std::optional<ir::Action> lower_timer_call(HookState& state, const jsx::Expr& call,
                                                         const jsx::Expr& callee,
                                                         ComponentNames& names);
// `const t = setTimeout(...)` as the start action plus the stored handle. True when `statement`
// (a `const` with one initializer) is such a call, consumed even when the lowering failed (the
// error is in `state`); false for any other `const`.
[[nodiscard]] bool lower_timer_const(HookState& state, const jsx::Expr& statement,
                                     ComponentNames& names, std::vector<ir::Action>& actions);
// The `handler::N` of the parameterless inline handler `name` declared in this component.
[[nodiscard]] std::optional<std::string> inline_handler_id(const HookState& state,
                                                           const std::string& name);

// ADR-104 decision 2: `await sleep(ms)` in an async effect body as an `await` action. Null with an
// error in `state` for anything else the statement could be.
[[nodiscard]] std::optional<ir::Action>
lower_await_statement(HookState& state, const jsx::Expr& statement, ComponentNames& names);
// `await svc.method(args)` on a manifest method declared `async` (issue #1524).
[[nodiscard]] std::optional<ir::Action>
lower_await_service_call(HookState& state, const jsx::Expr& call, ComponentNames& names);

// Issue #1524: `const r = await svc.method(args);` as an `await` action that binds `r`. True when
// `statement` (a `const` with one initializer) is an `await`, consumed even when the lowering
// failed (the error is in `state`); false for any other `const`.
[[nodiscard]] bool lower_await_const(HookState& state, const jsx::Expr& statement,
                                     ComponentNames& names, std::vector<ir::Action>& actions);

// Issue #1524: `const task = svc.asyncMethod(args)` binds a lazy `Task<T>` local. True when
// `statement` is that form (consumed even on failure; the error is in `state`); false otherwise.
[[nodiscard]] bool lower_task_const(HookState& state, const jsx::Expr& statement,
                                    ComponentNames& names, std::vector<ir::Action>& actions);
// Issue #1524: `await task` on a task local bound earlier in the async body.
[[nodiscard]] std::optional<ir::Action> lower_await_task(HookState& state,
                                                         const jsx::Expr& statement);
// Issue #1524: `try { } catch (e) { } finally { }` in an async effect body as a `Try` action.
[[nodiscard]] std::optional<ir::Action> lower_try_action(HookState& state,
                                                         const jsx::Expr& statement,
                                                         const jsx::Expr& arrow,
                                                         ComponentNames& names);

// ADR-124: `svc.m(a).then(r => ...).catch(e => ...).finally(() => ...)` as one `Try` action over
// `Await` steps (handler_chain.cpp). `is_chain_call` is the shape test; `usable_async_local` is
// true for a name the generated coroutine may declare as a C++ local.
[[nodiscard]] bool is_chain_call(const jsx::Expr& expr);

// ADR-124 slice 6 (handler_join.cpp): `Promise.all/race/allSettled([svc.a(), ...])` as a `Join`
// action over awaited service calls. `bind_join_names` names the destructured members (or the
// race winner); `lower_join_const` handles `const [a, b] = await Promise.all(...)` (true when the
// statement was a join or an array pattern, even on failure); `bind_join_arrow` binds the
// parameters of the `.then` that follows a join in a chain.
[[nodiscard]] bool is_join_call(const jsx::Expr& expr);
[[nodiscard]] std::optional<ir::Action> lower_join_call(HookState& state, const jsx::Expr& call,
                                                        ComponentNames& names);
[[nodiscard]] bool bind_join_names(HookState& state, ir::Action& join,
                                   const std::vector<std::string>& bound, ComponentNames& names,
                                   jsx::Span span);
[[nodiscard]] bool lower_join_const(HookState& state, const jsx::Expr& statement,
                                    ComponentNames& names, std::vector<ir::Action>& actions);
[[nodiscard]] bool bind_join_arrow(HookState& state, ir::Action& join, const jsx::Expr& arrow,
                                   ComponentNames& names);
[[nodiscard]] bool usable_async_local(const std::string& name);
// ADR-075 (handler_fetch.cpp): `fetch(url[, init]).then(r => r.json<T>())` as one `Await` step of
// method `fetch`: `callee` is the HTTP method, `args` the URL parts (literal, substitution, ...,
// literal) followed by one value per name of `headers`, `value` the body, `item` `json` or
// `text` and `result_type` the decoded type.
[[nodiscard]] std::optional<ir::Action> lower_fetch_step(HookState& state, const jsx::Expr& call,
                                                         const jsx::Expr& read,
                                                         ComponentNames& names);
// Whether `expr` is a call of the global `fetch`.
[[nodiscard]] bool is_fetch_start(HookState& state, const jsx::Expr& expr);
[[nodiscard]] std::optional<ir::Action> lower_chain_action(HookState& state,
                                                           const jsx::Expr& statement,
                                                           const jsx::Expr& arrow,
                                                           ComponentNames& names);

// One call statement as an action: a setter, an animated-value `.set(...)`, a ref `focus`/`blur`,
// or a callback prop. Shared by the body walk and by an `if` branch, so both accept exactly the
// same calls. `arrow` is the handler the statement belongs to, which a callback call needs to check
// that its argument is the handler's own parameter.
[[nodiscard]] std::optional<ir::Action> lower_call_action(HookState& state,
                                                          const jsx::Expr& statement,
                                                          const jsx::Expr& arrow,
                                                          ComponentNames& names);

// Issue #1612: `nav(href)` / `ctx.navigate(href)` on a handler-carrying static context. Defined in
// handler_actions.cpp.
[[nodiscard]] std::optional<ir::Action> lower_context_handler_call(HookState& state,
                                                                   const jsx::Expr& call,
                                                                   const jsx::Expr& callee,
                                                                   ComponentNames& names);

// Issue #1705: `condition ? call(...) : call(...)` as one `If` action — the conditional statement
// whose two arms are each a single call of the forms `lower_call_action` accepts, guarded by
// `condition`. A `!`-negated single call (`!guard && call(...)`) is the same action with the
// branches swapped: one guarded action whose guard is the negation. Defined in
// `handler_control.cpp` next to the `If` it reuses; shared by the body walk and by an `if` branch,
// so both accept the same conditional statements. Null without an error when the statement is
// neither form, so the caller reports the body rule.
[[nodiscard]] std::optional<ir::Action> lower_conditional_call(HookState& state,
                                                               const jsx::Expr& statement,
                                                               const jsx::Expr& arrow,
                                                               ComponentNames& names);

// One `if`/`else` statement as an `If` action: the condition is the `guard` and the two branches
// are the action lists. A nested `if` is an `If` inside one of them.
// `for (const x of <list>) { ... }` (ADR-111 item 1) as one `ForEach` action.
[[nodiscard]] std::optional<ir::Action> lower_for_each_action(HookState& state,
                                                              const jsx::Expr& statement,
                                                              const jsx::Expr& arrow,
                                                              ComponentNames& names);
[[nodiscard]] std::optional<ir::Action> lower_if_action(HookState& state,
                                                        const jsx::Expr& statement,
                                                        const jsx::Expr& arrow,
                                                        ComponentNames& names);

// The statements of one `if`/`else` branch. A branch is a `Block`, except an `else if`, which nests
// an `If` directly; both shapes are handled.
[[nodiscard]] std::vector<ir::Action> lower_branch(HookState& state, const jsx::Expr& branch,
                                                   const jsx::Expr& arrow, ComponentNames& names);

// Issue #1533: a `break`/`continue` statement as the matching jump action, checked against the
// loop depth and the async/try context `HookState` carries. Defined in `handler_loop.cpp`; shared
// by the body walk and the branch walk, replacing the early-`return` truncation both had.
[[nodiscard]] std::optional<ir::Action> lower_jump_action(HookState& state,
                                                          const jsx::Expr& statement);

// Issue #1533: a bare `return;` as the `Return` action. Null with no error when the statement is
// not a bare return, so the caller keeps its other forms; a valued return reports here.
[[nodiscard]] std::optional<ir::Action> lower_return_action(HookState& state,
                                                            const jsx::Expr& statement);

// The first `count` statements of `arrow` as actions, defined in `handler_actions.cpp`. The preview
// body walk (in `handler_control.cpp`) reuses it, so a preview body and a handler body accept the
// same statements.
[[nodiscard]] std::vector<ir::Action> lower_statements(HookState& state, const jsx::Expr& arrow,
                                                       std::size_t count);

} // namespace tessera::compiler::lowering::internal
