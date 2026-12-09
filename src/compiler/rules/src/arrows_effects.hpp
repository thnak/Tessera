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
[[nodiscard]] bool is_timer_clear_call(const Context& ctx, const jsx::Expr& expr,
                                       const std::vector<std::string>& handles);
[[nodiscard]] bool is_await_sleep(const Context& ctx, const jsx::Expr& expr);
[[nodiscard]] bool is_awaited_service_call(const Context& ctx, const jsx::Expr& expr);
[[nodiscard]] bool is_try_statement(const Context& ctx, const jsx::Expr& statement);

} // namespace tessera::compiler::rules::arrow_detail
