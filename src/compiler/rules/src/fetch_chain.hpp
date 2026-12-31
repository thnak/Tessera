// SPDX-License-Identifier: MIT

#pragma once

#include "reporter.hpp"

// The accepted form of the `fetch` shim (ADR-075 section 2; jsx-subset-v1-jsx.md section 12.4):
// `fetch(url[, init]).then(r => r.json<T>() | r.text())` followed by the ordinary chain links.
namespace tessera::compiler::rules::arrow_detail {

// Whether `expr` is a call of the global `fetch`.
[[nodiscard]] bool is_fetch_call(const Context& ctx, const jsx::Expr& expr);

// Checks the URL and the init of `call` and the first link of its chain, which must read the body.
// Reports every problem; false when the chain cannot be checked further.
[[nodiscard]] bool check_fetch(Context& ctx, const jsx::Expr& call, const jsx::Expr* first_link);

// Whether `expr` is the one chain link an awaited or joined `fetch` carries, its body read:
// `fetch(...).then(r => ...)`.
[[nodiscard]] bool is_fetch_read(const Context& ctx, const jsx::Expr& expr);

// Checks every `await fetch(...)...` in the async arrow `arrow`: the accepted form is the call
// with its body read and nothing else, `await fetch(url).then(r => r.json<T>())`.
void check_awaited_fetches(Context& ctx, const jsx::Expr& arrow);

} // namespace tessera::compiler::rules::arrow_detail
