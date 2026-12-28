// SPDX-License-Identifier: MIT

// The parenthesized/arrow disambiguation and the arrow parameter pattern
// (docs/specs/jsx-subset-v1.md sections 8.1 and 9), split from parser_primary.cpp by size.

#include "parser_internal.hpp"

#include <utility>

namespace tessera::compiler::jsx {

ExprPtr Parser::parse_arrow(std::uint32_t begin, ArrowSignature signature) {
    const bool is_async = std::exchange(next_arrow_async_, false);
    const bool effect_body = std::exchange(effect_body_allowed_, false);
    const AwaitScope await_scope(await_allowed_, is_async);
    // Issue #1524: only the callback arrow of a `useEffect` may hold an `async function`
    // declaration and a `void run();` start; a nested arrow starts with both off.
    const AwaitScope async_function_scope(async_function_allowed_, effect_body && !is_async);
    const AwaitScope void_scope(void_allowed_, effect_body && !is_async);
    // Issue #1533: a jump binds the innermost loop of its own arrow, so a nested arrow inside a
    // loop body starts at loop depth zero.
    const std::size_t outer_loops = loop_depth_;
    loop_depth_ = 0;
    struct RestoreLoops {
        std::size_t& ref;
        std::size_t value;
        ~RestoreLoops() {
            ref = value;
        }
    } restore_loops{loop_depth_, outer_loops};
    const std::optional<std::size_t> outer_switch = std::exchange(switch_depth_, std::nullopt);
    if (at_punct("=>")) { // a `function` declaration goes straight to its block
        advance(LexMode::Code);
    }
    std::vector<ExprPtr> body;
    bool block = false;
    if (at_punct("{")) {
        block = true;
        advance(LexMode::Code);
        // Issue #1533: `let` inside an arrow block body is the accumulating loop form; a nested
        // arrow starts with no accumulator binding of its own.
        const std::string outer_accumulator = std::exchange(accumulator_name_, std::string());
        ++block_body_depth_;
        const bool parsed = parse_statement_list(body);
        --block_body_depth_;
        accumulator_name_ = outer_accumulator;
        if (!parsed) {
            return nullptr;
        }
        if (!expect_punct("}", LexMode::Code)) {
            return nullptr;
        }
    } else {
        // `() => xs.forEach(...)` is the loop too, so the expression body counts as a statement.
        const std::size_t outer_begin = std::exchange(statement_begin_, cur_.span.offset);
        ExprPtr value = parse_expr();
        statement_begin_ = outer_begin;
        if (!value) {
            return nullptr;
        }
        if (tier_ != Tier::Interpreted && !keep_entry_patterns_ && is_for_each_statement(*value)) {
            block = true;
            value = desugar_for_each(std::move(value));
            if (!value) {
                return nullptr;
            }
        }
        body.push_back(std::move(value));
    }
    switch_depth_ = outer_switch;
    ExprPtr expr = make_expr(ExprKind::Arrow, begin);
    expr->params = std::move(signature.params);
    expr->param_bindings = std::move(signature.bindings);
    expr->param_pattern = std::move(signature.pattern);
    expr->array_pattern = std::move(signature.array_pattern);
    expr->param_types = std::move(signature.types);
    expr->return_type = std::move(signature.return_type);
    expr->operands = std::move(body);
    expr->arrow_block_body = block;
    expr->is_async = is_async;
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

ExprPtr Parser::parse_parenthesized_or_arrow() {
    const std::uint32_t begin = cur_.span.offset;
    // `(a, b) =>` and `(expr)` share a prefix, so try the arrow parameter list first and back
    // out (tokens, comments and diagnostics) when it is not one.
    Checkpoint saved = checkpoint();
    ArrowSignature signature;
    advance(LexMode::Code);
    const bool allow_pattern = std::exchange(allow_param_pattern_, false);
    const bool allow_array = std::exchange(allow_array_param_, false);
    const bool entry_param = std::exchange(allow_entry_param_, false);
    bool params_ok = true;
    if (tier_ == Tier::Interpreted || entry_param) {
        // ADR-140 section 3.3 (#1798): the interpreted tier parses object/array parameter
        // destructuring in any position, with plain parameters around it. The compiled tier
        // keeps the two legacy shapes its shims consume.
        params_ok = parse_interpreted_arrow_params(signature);
    } else {
        if (allow_array && at_punct("[")) {
            if (parse_array_pattern(signature.array_pattern)) {
                signature.params = signature.array_pattern;
                for (std::size_t i = 0; i < signature.params.size(); ++i) {
                    signature.types.emplace_back(nullptr);
                }
            } else {
                params_ok = false;
            }
        }
        if (allow_pattern && at_punct("{")) {
            if (parse_param_pattern(signature.pattern)) {
                signature.params.emplace_back("{}");
                signature.types.emplace_back(nullptr);
            } else {
                params_ok = false;
            }
        }
        while (params_ok && signature.pattern.empty() && signature.array_pattern.empty() &&
               !at_punct(")")) {
            if (!at_name()) {
                params_ok = false;
                break;
            }
            signature.params.emplace_back(cur_.text);
            advance(LexMode::Code);
            TypePtr type;
            if (at_punct(":")) { // typed parameter of a native handler (spec 9.3)
                advance(LexMode::Code);
                type = parse_type_expr();
                if (!type) {
                    params_ok = false;
                    break;
                }
            }
            signature.types.push_back(std::move(type));
            if (!at_punct(",")) {
                break;
            }
            advance(LexMode::Code);
        }
    }
    if (params_ok && at_punct(")")) {
        advance(LexMode::Code);
        // `(a: T): R =>`. In the then-branch of `c ? (a) : b => d` the colon belongs to the
        // conditional, so a return type is not tried there.
        if (at_punct(":") && conditional_then_depth_ == 0) {
            advance(LexMode::Code);
            signature.return_type = parse_type_expr();
            params_ok = signature.return_type != nullptr;
        }
        if (params_ok && at_punct("=>")) {
            return parse_arrow(begin, std::move(signature));
        }
    }
    fatal_ = false; // an error inside the attempt is re-found, or not, by the real parse
    restore(std::move(saved));
    advance(LexMode::Code);
    ExprPtr inner = parse_expr();
    if (!inner) {
        return nullptr;
    }
    if (!at_punct(")")) {
        fail_unexpected("`)`");
        return nullptr;
    }
    advance(LexMode::Code);
    inner->span = span_from(begin); // the node covers its parentheses
    return inner;
}

// ADR-140 section 3.1 (#1797): a `function` value in the interpreted tier. `cur_` is the first
// token after the `function` keyword. A named function expression records its name in `text` so
// the evaluator can bind the closure to itself for recursion.
bool Parser::parse_function_signature(ArrowSignature& signature, std::string& name) {
    name.clear();
    if (cur_.kind == TokenKind::Identifier) {
        name = std::string(cur_.text);
        advance(LexMode::Code);
    }
    if (!expect_punct("(", LexMode::Code)) {
        return false;
    }
    if (tier_ == Tier::Interpreted) {
        if (!parse_interpreted_arrow_params(signature)) {
            return false;
        }
    } else {
        while (!fatal_ && !at_punct(")")) {
            if (!at_name()) {
                fail_unexpected("a parameter name");
                return false;
            }
            signature.params.emplace_back(cur_.text);
            advance(LexMode::Code);
            TypePtr type;
            if (at_punct(":")) {
                advance(LexMode::Code);
                type = parse_type_expr();
                if (!type) {
                    return false;
                }
            }
            signature.types.push_back(std::move(type));
            if (!at_punct(",")) {
                break;
            }
            advance(LexMode::Code);
        }
    }
    if (!expect_punct(")", LexMode::Code)) {
        return false;
    }
    if (at_punct(":")) {
        advance(LexMode::Code);
        signature.return_type = parse_type_expr();
        if (!signature.return_type) {
            return false;
        }
    }
    return true;
}

ExprPtr Parser::parse_function_declaration(std::uint32_t begin, std::string& name) {
    ArrowSignature signature;
    if (!parse_function_signature(signature, name)) {
        return nullptr;
    }
    if (name.empty() || !at_punct("{")) {
        fail_unexpected(name.empty() ? "a function name" : "`{`");
        return nullptr;
    }
    return parse_arrow(begin, std::move(signature));
}

ExprPtr Parser::parse_function_value(std::uint32_t begin, bool require_name) {
    ArrowSignature signature;
    std::string name;
    if (!parse_function_signature(signature, name)) {
        return nullptr;
    }
    if (require_name && name.empty()) {
        fail_unexpected("a function name");
        return nullptr;
    }
    if (!expect_punct("{", LexMode::Code)) {
        return nullptr;
    }
    std::vector<ExprPtr> body;
    if (!parse_statement_list(body)) {
        return nullptr;
    }
    if (!expect_punct("}", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr expr = make_expr(ExprKind::Arrow, begin);
    expr->params = std::move(signature.params);
    expr->param_bindings = std::move(signature.bindings);
    expr->param_types = std::move(signature.types);
    expr->return_type = std::move(signature.return_type);
    expr->operands = std::move(body);
    expr->arrow_block_body = true;
    expr->text = std::move(name);
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

// `{ a, b: c }` of an arrow parameter: shorthand and renamed members, no defaults, no nesting.
bool Parser::parse_param_pattern(std::vector<ParamBinding>& pattern) {
    advance(LexMode::Code); // past `{`
    while (at_name()) {
        ParamBinding binding{std::string(cur_.text), std::string(cur_.text)};
        advance(LexMode::Code);
        if (at_punct(":")) {
            advance(LexMode::Code);
            if (!at_name()) {
                return false;
            }
            binding.local = std::string(cur_.text);
            advance(LexMode::Code);
        }
        pattern.push_back(std::move(binding));
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    if (pattern.empty() || !at_punct("}")) {
        return false;
    }
    advance(LexMode::Code);
    return true;
}

} // namespace tessera::compiler::jsx
