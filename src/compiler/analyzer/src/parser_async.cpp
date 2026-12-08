// SPDX-License-Identifier: MIT

// `async () => { ... }`, the callback of `useAsyncEffect` (ADR-104 decision 2, issue #1524). The
// parser accepts `async` only here and `await` only in the body of that arrow (parser_expr.cpp,
// parser_primary.cpp); the analyzer decides what the body may contain.

#include "parser_internal.hpp"

namespace tessera::compiler::jsx {

// `async () => { ... }` as the callback of `useAsyncEffect` (ADR-104 decision 2). The parameter
// list is empty and the body is a block: the analyzer decides what the block may contain.
ExprPtr Parser::parse_async_arrow() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `async`
    if (!at_punct("(")) {
        fail("TESSERA_JSX_SUBSET_ASYNC", "`async` is only supported as `async () => { ... }`",
             span_from(begin), "write the callback of `useAsyncEffect` as `async () => { ... }`");
        return nullptr;
    }
    next_arrow_async_ = true;
    ExprPtr arrow = parse_parenthesized_or_arrow();
    next_arrow_async_ = false;
    if (!arrow) {
        return nullptr;
    }
    if (arrow->kind != ExprKind::Arrow || !arrow->is_async || !arrow->params.empty() ||
        !arrow->arrow_block_body) {
        fail("TESSERA_JSX_SUBSET_ASYNC",
             "an async effect callback is `async () => { ... }`: no parameters and a block body",
             span_from(begin), "write `useAsyncEffect(async () => { ... }, [deps])`");
        return nullptr;
    }
    arrow->span = span_from(begin);
    return arrow;
}

} // namespace tessera::compiler::jsx
