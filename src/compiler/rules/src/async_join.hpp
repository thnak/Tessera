// SPDX-License-Identifier: MIT

// `Promise.all` / `Promise.race` / `Promise.allSettled` over a literal array of async service
// calls (ADR-124 decision 2 and 6, issue #1571 slice 6): shape predicates and the
// `TESSERA_JSX_ASYNC_JOIN` check. The join is one step of its async handler; lowering turns it
// into one `join` action whose children are the awaited calls.

#pragma once

#include "reporter.hpp"

namespace tessera::compiler::rules::arrow_detail {

// Children of one `Promise.*` (ADR-124 decision 6).
inline constexpr std::size_t kMaxJoinChildren = 8;

// `Promise.all(...)`, `Promise.race(...)`, `Promise.allSettled(...)`: any argument list.
[[nodiscard]] bool is_join_call(const jsx::Expr& expr);
// `await <join>` and `const x = await <join>` / `const [a, b] = await <join>`.
[[nodiscard]] bool is_join_statement(const jsx::Expr& statement);
// The join call under `await` (a statement or a const initializer), or null.
[[nodiscard]] const jsx::Expr* awaited_join(const jsx::Expr& statement);

// What a join resolves to, for the step typing of its continuation.
struct JoinShape {
    bool ok = false;          // the shape was accepted (otherwise JOIN was reported)
    std::size_t children = 0; // array length
    bool tuple = false;       // `all` / `allSettled`: a fixed-arity tuple, destructured
    bool can_fail = false;    // a child failure rejects the join (needs an error route)
    std::string race_type;    // `race`: the one child type
};

// Checks the shape of `call` and reports `TESSERA_JSX_ASYNC_JOIN` once for the first problem: not a
// literal array of 2 to 8 members, a member that is not a call of an async method of a `useService`
// service, a `race` over different result types, a void child where a value is bound.
JoinShape check_join(Context& ctx, const jsx::Expr& call, bool value_bound);

} // namespace tessera::compiler::rules::arrow_detail
