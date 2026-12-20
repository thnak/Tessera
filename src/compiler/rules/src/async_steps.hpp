// SPDX-License-Identifier: MIT

// Typed step helpers of the async handler analysis (ADR-124 decision 2 and 3): the await-binding
// shape, whether a `try` body holds a step, and the optional-chaining nullability warning. Split
// from async_handler.cpp at the file-size limit.

#pragma once

#include "reporter.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::rules {

// `const x = await svc.m(...)`: a binding of one awaited async service call.
[[nodiscard]] bool is_bound_await(const Context& ctx, const jsx::Expr& expr);

// A chain, a join or an `await` anywhere inside a callback. The parser already rejects an `await`
// in a nested arrow, so this is mainly the chain form of the `.finally` row.
[[nodiscard]] bool holds_chain_or_await(const jsx::Expr& expr);

// Whether a `try` body holds at least one step (an `await`, a task binding or a chain). A `try`
// with none has nothing to catch.
[[nodiscard]] bool block_has_async_step(const Context& ctx, const jsx::Expr& block);

// ADR-124 decision 2, optional-chaining row: warns `TESSERA_JSX_ASYNC_TYPE` when `callback` reads
// `name` with `?.` while the step's result type is not `optional<T>`.
void warn_optional_on_step(Context& ctx, const jsx::Expr& callback, std::string_view name,
                           const std::string& type);

// Warns for each non-optional `const x = await ...` binding of `arrow` that x is read with `?.`.
void check_optional_reads(Context& ctx, const jsx::Expr& arrow);

} // namespace tessera::compiler::rules
