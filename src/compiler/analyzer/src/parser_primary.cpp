// SPDX-License-Identifier: MIT

// Primary expressions (docs/specs/jsx-subset-v1.md section 8.1) and the arrow forms of section 9.

#include "parser_internal.hpp"

#include <utility>

namespace tessera::compiler::jsx {

ExprPtr Parser::parse_primary() {
    const std::uint32_t begin = cur_.span.offset;
    const bool async_ok = std::exchange(async_arrow_allowed_, false);
    switch (cur_.kind) {
    case TokenKind::Number: {
        const std::string text(cur_.text);
        const double number = cur_.number;
        advance(LexMode::Code);
        ExprPtr expr = make_expr(ExprKind::Number, begin);
        expr->text = text;
        expr->number = number;
        return expr;
    }
    case TokenKind::String: {
        std::string value = std::move(cur_.value);
        advance(LexMode::Code);
        ExprPtr expr = make_expr(ExprKind::String, begin);
        expr->text = std::move(value);
        return expr;
    }
    case TokenKind::TemplateString: {
        std::string value = std::move(cur_.value);
        advance(LexMode::Code);
        ExprPtr expr = make_expr(ExprKind::Template, begin);
        expr->template_strings.push_back(std::move(value));
        return expr;
    }
    case TokenKind::TemplateHead:
        return parse_template();
    case TokenKind::Identifier: {
        std::string name(cur_.text);
        advance(LexMode::Code);
        if (at_punct("=>")) {
            ArrowSignature signature;
            signature.params.push_back(std::move(name));
            signature.types.emplace_back();
            return parse_arrow(begin, std::move(signature));
        }
        ExprPtr expr = make_expr(ExprKind::Identifier, begin);
        expr->text = std::move(name);
        return expr;
    }
    case TokenKind::Keyword: {
        const std::string_view word = cur_.text;
        if (word == "true" || word == "false" || word == "null") {
            advance(LexMode::Code);
            ExprPtr expr = make_expr(word == "null" ? ExprKind::Null : ExprKind::Boolean, begin);
            expr->boolean = word == "true";
            return expr;
        }
        if (word == "async" && async_ok) {
            return parse_async_arrow();
        }
        if (word == "new") {
            return parse_new_expression();
        }
        return parse_rejected_keyword();
    }
    case TokenKind::Punct:
        if (at_punct("(")) {
            return parse_parenthesized_or_arrow();
        }
        if (at_punct("[")) {
            return parse_array();
        }
        if (at_punct("{")) {
            return parse_object();
        }
        if (at_punct("<")) {
            return parse_jsx_expression();
        }
        break;
    default:
        break;
    }
    fail_unexpected("an expression");
    return nullptr;
}

ExprPtr Parser::parse_rejected_keyword() {
    const std::string word(cur_.text);
    std::string_view code;
    std::string_view suggestion;
    if (word == "class" || word == "extends" || word == "new" || word == "this" ||
        word == "super") {
        code = "TESSERA_JSX_SUBSET_CLASS";
        suggestion = "use function components";
    } else if (word == "let" || word == "var") {
        code = "TESSERA_JSX_SUBSET_MUTATION";
        suggestion = "use `const` and state setters";
    } else if (word == "async" || word == "await" || word == "yield") {
        code = "TESSERA_JSX_SUBSET_ASYNC";
        suggestion = "use the async data primitives";
    } else if (word == "import" || word == "export") {
        code = "TESSERA_JSX_SUBSET_IMPORT";
        suggestion = "use named imports";
    } else if (word == "function") {
        code = "TESSERA_JSX_SUBSET_FUNCTION_VALUE";
        suggestion = "declare a handler";
    } else if (word == "typeof" || word == "void" || word == "delete" || word == "in" ||
               word == "instanceof") {
        code = "TESSERA_JSX_SUBSET_OPERATOR";
        suggestion = "not available in V1";
    } else if (word == "enum" || word == "interface") {
        code = "TESSERA_JSX_SUBSET_TYPES";
        suggestion = "use the types of the subset specification, section 5";
    } else if (word == "for" || word == "while" || word == "do") {
        code = "TESSERA_JSX_SUBSET_STATEMENT";
        suggestion = "a handler may loop with `for (const x of list) { ... }`; render a list with "
                     "`.map` and derive one with `filter`/`slice`";
    } else if (word == "break" || word == "continue") {
        code = "TESSERA_JSX_SUBSET_STATEMENT";
        suggestion = "a handler loop body is a list of statements with no jump; guard the "
                     "statements with `if` instead (ADR-111 item 1)";
    } else if (word != "type" && word != "as" && word != "from") {
        code = "TESSERA_JSX_SUBSET_STATEMENT";
        suggestion = "use `?:`, `&&` and `.map` inside JSX";
    }
    if (code.empty()) {
        fail_unexpected("an expression");
    } else {
        fail(code, "`" + word + "` is not supported", cur_.span, std::string(suggestion));
    }
    return nullptr;
}

// `return e` / `return` inside a block body. Which blocks may contain one (an effect cleanup, a
// preview body) is decided by the analyzer; the parser only records it.
ExprPtr Parser::parse_return_statement() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code);
    std::vector<ExprPtr> operands;
    if (!at_punct(";") && !at_punct("}")) {
        ExprPtr value = parse_expr();
        if (!value) {
            return nullptr;
        }
        operands.push_back(std::move(value));
    }
    ExprPtr expr = make_expr(ExprKind::Return, begin);
    expr->operands = std::move(operands);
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
    bool params_ok = true;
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
        if (cur_.kind != TokenKind::Identifier) {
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

// `{ a, b: c }` of an arrow parameter: shorthand and renamed members, no defaults, no nesting.
bool Parser::parse_param_pattern(std::vector<ParamBinding>& pattern) {
    advance(LexMode::Code); // past `{`
    while (cur_.kind == TokenKind::Identifier) {
        ParamBinding binding{std::string(cur_.text), std::string(cur_.text)};
        advance(LexMode::Code);
        if (at_punct(":")) {
            advance(LexMode::Code);
            if (cur_.kind != TokenKind::Identifier) {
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

ExprPtr Parser::parse_arrow(std::uint32_t begin, ArrowSignature signature) {
    const bool is_async = std::exchange(next_arrow_async_, false);
    const AwaitScope await_scope(await_allowed_, is_async);
    advance(LexMode::Code); // past `=>`
    std::vector<ExprPtr> body;
    bool block = false;
    if (at_punct("{")) {
        block = true;
        advance(LexMode::Code);
        if (!parse_statement_list(body)) {
            return nullptr;
        }
        if (!expect_punct("}", LexMode::Code)) {
            return nullptr;
        }
    } else {
        ExprPtr value = parse_expr();
        if (!value) {
            return nullptr;
        }
        body.push_back(std::move(value));
    }
    ExprPtr expr = make_expr(ExprKind::Arrow, begin);
    expr->params = std::move(signature.params);
    expr->param_pattern = std::move(signature.pattern);
    expr->array_pattern = std::move(signature.array_pattern);
    expr->param_types = std::move(signature.types);
    expr->return_type = std::move(signature.return_type);
    expr->operands = std::move(body);
    expr->arrow_block_body = block;
    expr->is_async = is_async;
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

// The statements of a `{ ... }` body, up to but not including the closing `}`. Shared by an arrow
// body and an `if`/`else` branch, so both accept the same forms (ADR-066 item 2).
bool Parser::parse_statement_list(std::vector<ExprPtr>& statements) {
    while (!fatal_ && !at_punct("}")) {
        ExprPtr statement = parse_block_statement();
        if (!statement) {
            return false;
        }
        // An `if` is self-terminating: it ends with its branch's `}`, so a `;` after it is optional
        // and a missing one is not an error. Every other statement needs its `;` (spec 3.6).
        const bool self_terminating = statement->kind == ExprKind::If ||
                                      statement->kind == ExprKind::Try ||
                                      statement->kind == ExprKind::ForOf;
        statements.push_back(std::move(statement));
        if (at_punct(";")) {
            advance(LexMode::Code);
        } else if (!self_terminating && !at_punct("}")) {
            fail_unexpected("`;` or `}`");
            return false;
        }
    }
    return true;
}

// One statement of a block body (ADR-066 item 2): `return`, `if`/`else`, `const`, or an expression.
// The forms are parsed here rather than rejected, because a handler body may now use them; which
// bodies may is the analyzer's decision (an effect body and a preview body have their own rules).
ExprPtr Parser::parse_block_statement() {
    if (cur_.is_keyword("return")) {
        return parse_return_statement();
    }
    if (cur_.is_keyword("if")) {
        return parse_if_statement();
    }
    if (cur_.is_keyword("switch")) {
        return parse_switch_statement();
    }
    if (cur_.is_keyword("try") && await_allowed_) {
        return parse_try_statement();
    }
    if (cur_.is_keyword("for")) {
        return parse_for_of_statement();
    }
    if (cur_.is_keyword("const")) {
        return parse_const_in_block();
    }
    return parse_expr();
}

// `switch (subject) { case <literal>: <statements> ... }` (ADR-066 item 4). Only the reducer form
// needs it: one `switch` on the action's `type`, each case returning a record. A `default` clause
// is accepted and must be last, because a closed action union has no other case to fall to.
ExprPtr Parser::parse_switch_statement() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `switch`
    if (!expect_punct("(", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr subject = parse_expr();
    if (!subject || !expect_punct(")", LexMode::Code)) {
        return nullptr;
    }
    if (!expect_punct("{", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr expr = make_expr(ExprKind::Switch, begin);
    expr->operands.push_back(std::move(subject));
    bool seen_default = false;
    while (!fatal_ && !at_punct("}")) {
        if (cur_.is_keyword("case")) {
            if (seen_default) {
                fail("TESSERA_JSX_SUBSET_STATEMENT", "a `case` after `default` is unreachable",
                     cur_.span, "put `default` last");
                return nullptr;
            }
            advance(LexMode::Code);
            ExprPtr label = parse_expr();
            if (!label || !expect_punct(":", LexMode::Code)) {
                return nullptr;
            }
            ExprPtr body = parse_case_body();
            if (!body) {
                return nullptr;
            }
            // The case is a `Block` whose first operand is the label, so the lowering reads the
            // label and the statements from one node.
            body->operands.insert(body->operands.begin(), std::move(label));
            expr->operands.push_back(std::move(body));
            continue;
        }
        if (cur_.is_keyword("default")) {
            if (seen_default) {
                fail("TESSERA_JSX_SUBSET_STATEMENT", "a `switch` has one `default`", cur_.span);
                return nullptr;
            }
            seen_default = true;
            advance(LexMode::Code);
            if (!expect_punct(":", LexMode::Code)) {
                return nullptr;
            }
            ExprPtr body = parse_case_body();
            if (!body) {
                return nullptr;
            }
            expr->operands.push_back(std::move(body));
            continue;
        }
        fail_unexpected("`case`, `default` or `}`");
        return nullptr;
    }
    if (!expect_punct("}", LexMode::Code)) {
        return nullptr;
    }
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

// The statements of one `case`, up to the next `case`, `default` or the closing `}`. A `break` is
// accepted and ignored: every case of a reducer returns, so a fall-through has nothing to break out
// of.
ExprPtr Parser::parse_case_body() {
    const std::uint32_t begin = cur_.span.offset;
    ExprPtr block = make_expr(ExprKind::Block, begin);
    while (!fatal_ && !at_punct("}") && !cur_.is_keyword("case") && !cur_.is_keyword("default")) {
        if (cur_.is_keyword("break")) {
            advance(LexMode::Code);
            if (at_punct(";")) {
                advance(LexMode::Code);
            }
            continue;
        }
        ExprPtr statement = parse_block_statement();
        if (!statement) {
            return nullptr;
        }
        block->operands.push_back(std::move(statement));
        if (at_punct(";")) {
            advance(LexMode::Code);
        }
    }
    block->span = span_from(begin);
    return finish_node(*block) ? std::move(block) : nullptr;
}

// `if (cond) <statement> [else <statement>]`, where a statement is a block or a single statement.
// The condition is a pure expression; the branches are statement lists so a block and a bare
// statement are the same shape to every later pass.
ExprPtr Parser::parse_if_statement() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `if`
    if (!expect_punct("(", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr condition = parse_expr();
    if (!condition || !expect_punct(")", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr then_branch = parse_branch_block();
    if (!then_branch) {
        return nullptr;
    }
    ExprPtr else_branch;
    if (cur_.is_keyword("else")) {
        advance(LexMode::Code);
        // `else if (...)` is the same node nested in the else branch, so a chain needs no new kind.
        else_branch = cur_.is_keyword("if") ? parse_if_statement() : parse_branch_block();
        if (!else_branch) {
            return nullptr;
        }
    }
    ExprPtr expr = make_expr(ExprKind::If, begin);
    expr->operands.push_back(std::move(condition));
    expr->operands.push_back(std::move(then_branch));
    if (else_branch) {
        expr->operands.push_back(std::move(else_branch));
    }
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

// The body of an `if`/`else` branch: a `{ ... }` block or one statement. Either way the result is a
// block expression whose operands are the statements, so the lowering has one shape to walk.
ExprPtr Parser::parse_branch_block() {
    const std::uint32_t begin = cur_.span.offset;
    ExprPtr block = make_expr(ExprKind::Block, begin);
    if (at_punct("{")) {
        advance(LexMode::Code);
        if (!parse_statement_list(block->operands)) {
            return nullptr;
        }
        if (!expect_punct("}", LexMode::Code)) {
            return nullptr;
        }
    } else {
        ExprPtr statement = parse_block_statement();
        if (!statement) {
            return nullptr;
        }
        block->operands.push_back(std::move(statement));
    }
    block->span = span_from(begin);
    return finish_node(*block) ? std::move(block) : nullptr;
}
} // namespace tessera::compiler::jsx
