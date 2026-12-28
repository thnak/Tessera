// SPDX-License-Identifier: MIT

// Component-body statement parsing (jsx-subset-v1.md section 6, ADR-140 section 3.1): `const`
// declarations and interpreted-tier local function declarations.

#include "parser_internal.hpp"

namespace tessera::compiler::jsx {

bool Parser::parse_statement(ModuleItem& item) {
    Statement statement;
    const std::uint32_t begin = cur_.span.offset;
    if (cur_.is_keyword("const")) {
        if (!parse_const_statement(statement)) {
            return false;
        }
    } else if (cur_.is_keyword("function")) {
        // A local function declaration inside a component body is `const name = (...) => { ... }`:
        // a declared handler in the compiled tier, and in the interpreted tier (ADR-140 section
        // 3.1, #1797) a function value that may call itself by name.
        advance(LexMode::Code); // past `function`
        std::string name;
        ExprPtr arrow;
        if (tier_ == Tier::Interpreted) {
            arrow = parse_function_value(begin, true);
            name = arrow ? arrow->text : std::string();
        } else {
            arrow = parse_function_declaration(begin, name);
        }
        if (!arrow) {
            return false;
        }
        statement.kind = StatementKind::Const;
        statement.names.push_back(std::move(name));
        statement.init = std::move(arrow);
        statement.span = span_from(begin);
        if (at_punct(";")) {
            advance(LexMode::Code);
        }
        item.body.push_back(std::move(statement));
        return true;
    } else {
        statement.kind = StatementKind::Expression;
        statement.init = parse_expr();
        if (!statement.init) {
            return false;
        }
        expect_semicolon();
    }
    statement.span = span_from(begin);
    // ADR-050 section 3.1 (issue #177): remember a `useService` binding so a later `nav.push(...)`
    // is left to the rules pass instead of being taken for an array method.
    if (statement.kind == StatementKind::Const && !statement.array_pattern &&
        statement.names.size() == 1 && statement.init && statement.init->kind == ExprKind::Call &&
        !statement.init->operands.empty() &&
        statement.init->operands[0]->kind == ExprKind::Identifier &&
        statement.init->operands[0]->text == "useService") {
        service_bindings_.insert(statement.names.front());
    }
    item.body.push_back(std::move(statement));
    return true;
}

} // namespace tessera::compiler::jsx
