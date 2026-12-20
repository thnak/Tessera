// SPDX-License-Identifier: MIT

// `async () => { ... }`: the callback of `useAsyncEffect` (ADR-104 decision 2, issue #1524) and an
// async handler (ADR-124: a declared `const save = async () => ...` or a JSX attribute value). The
// parser accepts `async` only in those positions and `await` only in the body of that arrow
// (parser_expr.cpp, parser_primary.cpp); the analyzer decides what the body may contain.

#include "parser_internal.hpp"

#include <utility>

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

// Issue #1524: `async function run() { ... }` inside the callback of a `useEffect` (the
// `useEffect(() => { void run(); async function run() { ... } })` spelling). The async-effect
// rewrite folds the body into the effect arrow; `await` is allowed in the declaration's body and
// nowhere else. Parameters are rejected here because an async effect reads state and props.
ExprPtr Parser::parse_async_function_statement() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `async`
    if (!cur_.is_keyword("function")) {
        fail("TESSERA_JSX_SUBSET_ASYNC", "`async` in a `useEffect` body is `async function run()`",
             span_from(begin),
             "write `void run(); async function run() { ... }` inside the `useEffect` arrow");
        return nullptr;
    }
    advance(LexMode::Code); // past `function`
    if (at_punct("*")) {
        // ADR-124 decision 2 and 9: an async generator is a suspended frame with no owner, so it
        // keeps `TESSERA_JSX_SUBSET_ASYNC` rather than the generic unexpected-token parse error.
        fail("TESSERA_JSX_SUBSET_ASYNC",
             "an async generator is not supported: a generator has no owning effect",
             span_from(begin),
             "use `useObservable` (ADR-050), or a `bind::` method for a native stream");
        return nullptr;
    }
    if (cur_.kind != TokenKind::Identifier) {
        fail_unexpected("a name for the async function");
        return nullptr;
    }
    ExprPtr expr = make_expr(ExprKind::AsyncFunction, begin);
    expr->text = std::string(cur_.text);
    advance(LexMode::Code);
    if (!expect_punct("(", LexMode::Code)) {
        return nullptr;
    }
    if (!at_punct(")")) {
        fail("TESSERA_JSX_SUBSET_ASYNC",
             "an async function declared in a `useEffect` body takes no parameters", cur_.span,
             "read state and props from the enclosing component instead");
        return nullptr;
    }
    advance(LexMode::Code);
    if (!at_punct("{")) {
        fail_unexpected("`{`");
        return nullptr;
    }
    const AwaitScope await_scope(await_allowed_, true);
    const AwaitScope nested_async_scope(async_function_allowed_, false);
    const AwaitScope void_scope(void_allowed_, false);
    ExprPtr block = parse_branch_block();
    if (!block) {
        return nullptr;
    }
    expr->operands = std::move(block->operands);
    expr->arrow_block_body = true;
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

} // namespace tessera::compiler::jsx
