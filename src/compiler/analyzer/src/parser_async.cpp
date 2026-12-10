// SPDX-License-Identifier: MIT

// `async () => { ... }`: the callback of `useAsyncEffect` (ADR-104 decision 2, issue #1524) and an
// async handler (ADR-124: a declared `const save = async () => ...` or a JSX attribute value). The
// parser accepts `async` only in those positions and `await` only in the body of that arrow
// (parser_expr.cpp, parser_primary.cpp); the analyzer decides what the body may contain.

#include "parser_internal.hpp"

namespace tessera::compiler::jsx {

// `async (...) => { ... }` with a block body: the analyzer decides what the block may contain and
// whether the parameter list is allowed (an async effect has none).
ExprPtr Parser::parse_async_arrow() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `async`
    if (!at_punct("(")) {
        fail("TESSERA_JSX_SUBSET_ASYNC",
             "`async` is only supported as an arrow function with a block body", span_from(begin),
             "write an async handler as `async () => { ... }` or the callback of `useAsyncEffect`");
        return nullptr;
    }
    next_arrow_async_ = true;
    ExprPtr arrow = parse_parenthesized_or_arrow();
    next_arrow_async_ = false;
    if (!arrow) {
        return nullptr;
    }
    if (arrow->kind != ExprKind::Arrow || !arrow->is_async || !arrow->arrow_block_body) {
        fail("TESSERA_JSX_SUBSET_ASYNC", "an async function is `async () => { ... }`: a block body",
             span_from(begin), "write the body in braces: `async () => { ... }`");
        return nullptr;
    }
    arrow->span = span_from(begin);
    return arrow;
}

} // namespace tessera::compiler::jsx
