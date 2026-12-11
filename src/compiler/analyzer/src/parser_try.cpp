// SPDX-License-Identifier: MIT

// `try { } catch (e) { } finally { }` of an async effect body (issue #1524, ADR-104 decision 2).
// Split out of `parser_primary.cpp` (500-line hard limit), together with `const` in a block body.

#include "parser_internal.hpp"

namespace tessera::compiler::jsx {

// `try { ... } [catch [(name)] { ... }] [finally { ... }]` (issue #1524). Each clause is a braced
// block of the statements an async effect body holds; the analyzer decides which are allowed.
ExprPtr Parser::parse_try_statement() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `try`
    ExprPtr expr = make_expr(ExprKind::Try, begin);
    const auto block = [&]() -> ExprPtr {
        if (!at_punct("{")) {
            fail_unexpected("`{`");
            return nullptr;
        }
        return parse_branch_block();
    };
    ExprPtr body = block();
    if (!body) {
        return nullptr;
    }
    expr->operands.push_back(std::move(body));
    ExprPtr catch_block;
    ExprPtr finally_block;
    if (cur_.is_keyword("catch")) {
        advance(LexMode::Code);
        expr->boolean = true;
        if (at_punct("(")) {
            advance(LexMode::Code);
            if (cur_.kind != TokenKind::Identifier) {
                fail_unexpected("a name for the caught error");
                return nullptr;
            }
            expr->text = std::string(cur_.text);
            advance(LexMode::Code);
            if (at_punct(":")) {
                advance(LexMode::Code);
                if (!parse_type_expr()) {
                    return nullptr;
                }
            }
            if (!expect_punct(")", LexMode::Code)) {
                return nullptr;
            }
        }
        catch_block = block();
        if (!catch_block) {
            return nullptr;
        }
    }
    if (cur_.is_keyword("finally")) {
        advance(LexMode::Code);
        finally_block = block();
        if (!finally_block) {
            return nullptr;
        }
    }
    if (!catch_block && !finally_block) {
        fail("TESSERA_JSX_SUBSET_STATEMENT", "a `try` needs a `catch` or a `finally`",
             span_from(begin), "add `catch (e) { ... }`");
        return nullptr;
    }
    const auto empty_block = [&]() { return make_expr(ExprKind::Block, begin); };
    expr->operands.push_back(catch_block ? std::move(catch_block) : empty_block());
    expr->operands.push_back(finally_block ? std::move(finally_block) : empty_block());
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

// `const x = <PureExpr>;` inside a block body (ADR-066 item 2). The name is recorded on the node so
// the lowering can bind it; the value is a pure expression, because a handler body has no
// statements beyond the ones this file parses.
ExprPtr Parser::parse_const_in_block() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `const`
    if (at_punct("[")) {
        return parse_const_array_pattern(begin);
    }
    if (cur_.kind != TokenKind::Identifier) {
        fail_unexpected("a name after `const`");
        return nullptr;
    }
    ExprPtr expr = make_expr(ExprKind::Const, begin);
    expr->text = std::string(cur_.text);
    advance(LexMode::Code);
    if (at_punct(":")) {
        advance(LexMode::Code);
        expr->type_annotation = parse_type_expr();
        if (!expr->type_annotation) {
            return nullptr;
        }
    }
    if (!expect_punct("=", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr value = parse_expr();
    if (!value) {
        return nullptr;
    }
    expr->operands.push_back(std::move(value));
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

// `[a, b]` of an arrow parameter or a `const`: plain names, no holes, defaults, rest or nesting.
bool Parser::parse_array_pattern(std::vector<std::string>& names) {
    advance(LexMode::Code); // past `[`
    while (cur_.kind == TokenKind::Identifier) {
        names.emplace_back(cur_.text);
        advance(LexMode::Code);
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    if (names.empty() || !at_punct("]")) {
        return false;
    }
    advance(LexMode::Code);
    return true;
}

// `const [a, b] = await Promise.all([...]);` (ADR-124 slice 6): the one array destructuring the
// subset has, in an async body, over an awaited value. The analyzer checks the initializer is a
// `Promise.*` join.
ExprPtr Parser::parse_const_array_pattern(std::uint32_t begin) {
    ExprPtr expr = make_expr(ExprKind::Const, begin);
    expr->text = "[]";
    if (!await_allowed_ || !parse_array_pattern(expr->array_pattern)) {
        fail("TESSERA_JSX_SUBSET_STATEMENT",
             "array destructuring is only supported as `const [a, b] = await Promise.all([...])` "
             "in an async handler",
             span_from(begin), "bind each name with `const`, or await a `Promise.all`");
        return nullptr;
    }
    if (!expect_punct("=", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr value = parse_expr();
    if (!value) {
        return nullptr;
    }
    expr->operands.push_back(std::move(value));
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

} // namespace tessera::compiler::jsx
