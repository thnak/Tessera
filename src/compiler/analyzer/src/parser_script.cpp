// SPDX-License-Identifier: MIT

// The script dialect (tessera/compiler/jsx/script.hpp): the top level of a module, the statements
// a component file does not have, and type annotations, which are skipped.

#include "parser_internal.hpp"
#include "tessera/compiler/jsx/script.hpp"

#include <utility>

namespace tessera::compiler::jsx {

namespace {

constexpr std::string_view kSyntax = "TESSERA_MOCK_SYNTAX";

} // namespace

// Types are erased, so any TypeScript type is accepted: the tokens of one type are skipped by
// bracket depth. A type goes on after `|`, `&`, `.`, `=>`, `extends` and `keyof`, and before `[`.
TypePtr Parser::skip_type() {
    const std::uint32_t begin = cur_.span.offset;
    std::size_t depth = 0;
    bool expect_part = true;
    while (cur_.kind != TokenKind::Eof && !fatal_) {
        const std::string_view text = cur_.text;
        const bool punct = cur_.kind == TokenKind::Punct;
        const bool open = punct && (text == "{" || text == "(" || text == "[" || text == "<");
        const bool close = punct && (text == "}" || text == ")" || text == "]" || text == ">" ||
                                     text == ">>" || text == ">>>");
        if (depth == 0) {
            const bool joins = (punct && (text == "|" || text == "&" || text == "." ||
                                          text == "=>" || text == "?" || text == ":")) ||
                               text == "extends";
            if (close || (!expect_part && !joins && !(punct && (text == "[" || text == "<")))) {
                break;
            }
            // `?` and `:` belong to the type only inside a conditional type after `extends`.
            if (punct && (text == "?" || text == ":")) {
                break;
            }
            expect_part = joins || text == "keyof" || text == "typeof" || text == "readonly";
        }
        if (open) {
            ++depth;
        } else if (close) {
            const std::size_t count = punct && text[0] == '>' ? text.size() : 1;
            depth = depth >= count ? depth - count : 0;
        }
        advance(LexMode::Code);
    }
    if (depth != 0 || cur_.span.offset == begin) {
        fail_unexpected("a type");
        return nullptr;
    }
    auto type = std::make_unique<TypeNode>();
    type->span = span_from(begin);
    return type;
}

// `let name[: T] [= value]`, one name: a `Const` node whose `boolean` marks it assignable.
ExprPtr Parser::parse_script_let() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `let`
    if (cur_.kind != TokenKind::Identifier) {
        fail_unexpected("a name after `let`");
        return nullptr;
    }
    ExprPtr expr = make_expr(ExprKind::Const, begin);
    expr->text = std::string(cur_.text);
    expr->boolean = true;
    advance(LexMode::Code);
    if (at_punct(":")) {
        advance(LexMode::Code);
        if (!skip_type()) {
            return nullptr;
        }
    }
    if (at_punct("=")) {
        advance(LexMode::Code);
        ExprPtr value = parse_expr();
        if (!value) {
            return nullptr;
        }
        expr->operands.push_back(std::move(value));
    }
    expr->span = span_from(begin);
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

// `function name(...) { ... }`: a `const` holding the function value, which names itself.
ExprPtr Parser::parse_script_function() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `function`
    ExprPtr arrow = parse_function_value(begin, true);
    if (!arrow) {
        return nullptr;
    }
    ExprPtr named = make_expr(ExprKind::Const, begin);
    named->text = arrow->text;
    named->operands.push_back(std::move(arrow));
    return finish_node(*named) ? std::move(named) : nullptr;
}

// `while (test) body` and `for (init; test; update) body`: a `Loop` node whose operands are the
// init block, the test, the update block and the body.
ExprPtr Parser::make_loop(std::uint32_t begin, ExprPtr init, ExprPtr test, ExprPtr update) {
    const LoopScope scope(*this);
    ExprPtr body = parse_branch_block();
    if (!body) {
        return nullptr;
    }
    ExprPtr loop = make_expr(ExprKind::Loop, begin);
    loop->operands.push_back(std::move(init));
    loop->operands.push_back(std::move(test));
    loop->operands.push_back(std::move(update));
    loop->operands.push_back(std::move(body));
    return finish_node(*loop) ? std::move(loop) : nullptr;
}

ExprPtr Parser::parse_script_while() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `while`
    if (!expect_punct("(", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr test = parse_expr();
    if (!test || !expect_punct(")", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr init = make_expr(ExprKind::Block, begin);
    ExprPtr update = make_expr(ExprKind::Block, begin);
    return make_loop(begin, std::move(init), std::move(test), std::move(update));
}

// Past `for (`: a classic three part head. `for (const x of list)` stays parse_for_of_statement.
ExprPtr Parser::parse_script_for(std::uint32_t begin) {
    ExprPtr init = make_expr(ExprKind::Block, begin);
    if (!at_punct(";")) {
        ExprPtr first = cur_.is_keyword("let")     ? parse_script_let()
                        : cur_.is_keyword("const") ? parse_const_in_block()
                                                   : parse_expr();
        if (!first) {
            return nullptr;
        }
        init->operands.push_back(std::move(first));
    }
    if (!finish_node(*init) || !expect_punct(";", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr test;
    if (at_punct(";")) {
        test = make_expr(ExprKind::Boolean, cur_.span.offset);
        test->boolean = true;
    } else {
        test = parse_expr();
    }
    if (!test || !expect_punct(";", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr update = make_expr(ExprKind::Block, cur_.span.offset);
    if (!at_punct(")")) {
        ExprPtr step = parse_expr();
        if (!step) {
            return nullptr;
        }
        update->operands.push_back(std::move(step));
    }
    if (!finish_node(*update) || !expect_punct(")", LexMode::Code)) {
        return nullptr;
    }
    return make_loop(begin, std::move(init), std::move(test), std::move(update));
}

// `throw value`: a `Return` node whose text says so.
ExprPtr Parser::parse_script_throw() {
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `throw`
    ExprPtr value = parse_expr();
    if (!value) {
        return nullptr;
    }
    ExprPtr expr = make_expr(ExprKind::Return, begin);
    expr->text = "throw";
    expr->operands.push_back(std::move(value));
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

// Past `type` or `interface`: the whole declaration is a type and is dropped.
bool Parser::skip_type_declaration(bool interface) {
    advance(LexMode::Code);
    // The name, its type parameters and `extends` clauses read as one type.
    if (!skip_type()) {
        return false;
    }
    if (interface) {
        while (at_punct(",")) {
            advance(LexMode::Code);
            if (!skip_type()) {
                return false;
            }
        }
        if (!at_punct("{")) {
            fail_unexpected("`{`");
            return false;
        }
        std::size_t depth = 0;
        do {
            depth += at_punct("{") ? 1 : 0;
            depth -= at_punct("}") ? 1 : 0;
            advance(LexMode::Code);
        } while (depth != 0 && cur_.kind != TokenKind::Eof);
        return depth == 0;
    }
    if (!expect_punct("=", LexMode::Code)) {
        return false;
    }
    if (at_punct("|")) {
        advance(LexMode::Code);
    }
    return skip_type() != nullptr;
}

bool Parser::parse_script_item(ScriptModule& module) {
    const std::uint32_t begin = cur_.span.offset;
    bool exported = false;
    if (cur_.is_keyword("import")) {
        fail("TESSERA_MOCK_IMPORT_UNSUPPORTED", "a mock has no imports", cur_.span,
             "write the values in the mock file");
        return false;
    }
    if (cur_.is_keyword("export")) {
        advance(LexMode::Code);
        if (cur_.is_keyword("default")) {
            advance(LexMode::Code);
            if (module.exported) {
                fail(kSyntax, "a module has one `export default`", span_from(begin));
                return false;
            }
            module.exported = parse_expr();
            return module.exported != nullptr;
        }
        exported = true;
    }
    if (cur_.is_keyword("type") || cur_.is_keyword("interface")) {
        return skip_type_declaration(cur_.is_keyword("interface"));
    }
    if (exported) {
        fail("TESSERA_MOCK_IMPORT_UNSUPPORTED", "a mock exports only its default value",
             span_from(begin), "write `export default defineMock({ ... })`");
        return false;
    }
    return parse_statement_into(module.statements);
}

ScriptModule Parser::parse_script_root() {
    ScriptModule module;
    advance(LexMode::Code);
    while (cur_.kind != TokenKind::Eof && !fatal_) {
        if (at_punct(";")) {
            advance(LexMode::Code);
            continue;
        }
        if (!parse_script_item(module) && !fatal_) {
            break;
        }
    }
    return module;
}

ScriptParseResult parse_script(std::string_view source, const Limits& limits) {
    FrontEndOptions options;
    options.tier = Tier::Interpreted;
    Parser parser(source, limits, options);
    parser.set_script();
    ScriptParseResult result;
    result.module = parser.parse_script_root();
    auto parsed = parser.finish(std::unique_ptr<Expr>());
    result.diagnostics = std::move(parsed.diagnostics);
    return result;
}

} // namespace tessera::compiler::jsx
