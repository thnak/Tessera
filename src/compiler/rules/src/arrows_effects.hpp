// SPDX-License-Identifier: MIT

#pragma once

#include "reporter.hpp"

// The effect-body statement forms of an inline effect (timers, `await`, `try`; ADR-104, issue
// #1524), split from arrows.cpp. `handler_statement` and `setter_only` are the arrow
// classification predicates that file keeps, which these forms build on.
namespace tessera::compiler::rules::arrow_detail {

[[nodiscard]] bool handler_statement(const Context& ctx, const jsx::Expr& statement);
[[nodiscard]] bool setter_only(const Context& ctx, const jsx::Expr& arrow);

[[nodiscard]] bool is_timer_start_call(const Context& ctx, const jsx::Expr& expr);
// `tesseraTimeout(cb, ms)` / `tesseraInterval(cb, ms)`, what `useTimeout` and `useInterval` rewrite
// to: a timer that runs the callback of the latest render, so the callback's reads are no
// dependencies of the effect (state-updates-v1 section 4).
[[nodiscard]] bool is_latest_timer_call(const Context& ctx, const jsx::Expr& expr);
// The first `setTimeout`/`setInterval` call anywhere inside `expr` (a nested callback included),
// or null. A timer is allowed in an effect body only (ADR-104 decision 1); a handler or a chain
// continuation that holds one is `TESSERA_JSX_SUBSET_ASYNC` (ADR-124 decision 2).
[[nodiscard]] const jsx::Expr* find_timer_call(const Context& ctx, const jsx::Expr& expr);
[[nodiscard]] bool is_timer_clear_call(const Context& ctx, const jsx::Expr& expr,
                                       const std::vector<std::string>& handles);
// Issue #1611: `tesseraClock(setter, ms)`, the clock intrinsic `useNow` rewrites to.
[[nodiscard]] bool is_clock_call(const Context& ctx, const jsx::Expr& expr);
// Reports a malformed `{ keepAlive }` option on a timer/clock call by name.
void check_timer_options(Context& ctx, const jsx::Expr& arrow);
[[nodiscard]] bool is_await_sleep(const Context& ctx, const jsx::Expr& expr);
[[nodiscard]] bool is_awaited_service_call(const Context& ctx, const jsx::Expr& expr);
[[nodiscard]] bool is_try_statement(const Context& ctx, const jsx::Expr& statement);
// Issue #1533: whether a statement holds a `break`/`continue`/bare `return` anywhere inside it
// (an `if` branch or a loop body included), for the async naming checks in arrows.cpp.
[[nodiscard]] bool holds_jump_or_return(const jsx::Expr& statement);
// ADR-124: each async handler or chain owns one slot of its component; the bound is 8.
void count_async_slot(Context& ctx, const jsx::Expr& arrow);
// ADR-104 decision 2: an async effect is an inline body with no cleanup and no jump.
void check_async_effect(Context& ctx, const EffectInfo& effect);
// Issue #1524: the `onError` callback of an effect (async only; setter, dispatch, service calls).
void check_effect_on_error(Context& ctx, const EffectInfo& effect);

// ADR-124 (async_handler.cpp). The bounds are constants of the model: 8 steps in one chain or
// async handler, 8 async call sites (slots) in one component.
inline constexpr std::size_t kMaxAsyncSteps = 8;
inline constexpr std::size_t kMaxAsyncSlots = 8;

// `call.then(...).catch(...).finally(...)`: a call whose callee is a chain method.
[[nodiscard]] bool chain_statement(const jsx::Expr& expr);
// A statement of an `async` handler body: a handler statement, a chain, an await form or a `try`.
[[nodiscard]] bool is_async_handler_statement(const Context& ctx, const jsx::Expr& statement);
// Whether every statement of `arrow` is one an inline handler may hold: setter calls and chains,
// plus the await forms when the arrow is `async`.
[[nodiscard]] bool is_handler_body(const Context& ctx, const jsx::Expr& arrow);
// Whether the handler is async or starts a chain, so it owns an async slot.
[[nodiscard]] bool uses_async(const jsx::Expr& arrow);
// Bounds, error route, step typing and chain shape of one async handler arrow.
void check_async_handler(Context& ctx, const jsx::Expr& arrow);
void report_error_route(Context& ctx, jsx::Span span);

} // namespace tessera::compiler::rules::arrow_detail
