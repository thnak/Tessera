// SPDX-License-Identifier: MIT

// Handler statements the compiled tier rewrites to forms it already lowers (issue #1533):
//
//   switch (x) { ... }                  ->  if/else if/else            (parser_switch.cpp)
//   xs.forEach((x) => body);            ->  for (const x of xs.values()) body, `return;` ->
//   `continue;` const { a, b: c } = row;            ->  const a = row.a; const c = row.b; for
//   (const { a } of rows) body      ->  for (const tsr_row of rows) { const a = tsr_row.a; body }
//
// The interpreted tier runs these natively and is left alone.

#include "hook_expansion_internal.hpp"
#include "parser_internal.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx {
namespace {

// Rewrites the bare `return;` of a `forEach` callback to `continue;`. False when a `return` has no
// loop form: with a value, or inside a nested loop (it would continue that one).
bool returns_to_continue(Expr& statement, bool nested) {
    if (statement.kind == ExprKind::Return) {
        if (!statement.operands.empty() || nested) {
            return false;
        }
        statement.kind = ExprKind::BreakContinue;
        statement.text = "continue";
        return true;
    }
    if (statement.kind != ExprKind::If && statement.kind != ExprKind::Block &&
        statement.kind != ExprKind::ForOf && statement.kind != ExprKind::Try) {
        return true;
    }
    const bool inner = nested || statement.kind == ExprKind::ForOf;
    for (ExprPtr& operand : statement.operands) {
        if (operand && !returns_to_continue(*operand, inner)) {
            return false;
        }
    }
    return true;
}

} // namespace

bool is_plain_reference(const Expr& expr) {
    if (expr.kind == ExprKind::Identifier) {
        return true;
    }
    return (expr.kind == ExprKind::Member || expr.kind == ExprKind::OptionalMember) &&
           expr.text != "[]" && expr.operands.size() == 1 && expr.operands[0] &&
           is_plain_reference(*expr.operands[0]);
}

bool is_for_each_statement(const Expr& call) {
    if (call.kind != ExprKind::Call || call.operands.size() != 2 || !call.operands[0] ||
        !call.operands[1]) {
        return false;
    }
    const Expr& callee = *call.operands[0];
    const Expr& arrow = *call.operands[1];
    return callee.kind == ExprKind::Member && callee.text == "forEach" &&
           callee.operands.size() == 1 && arrow.kind == ExprKind::Arrow && !arrow.is_async &&
           arrow.params.size() == 1 && arrow.params[0] != "[]" && arrow.params[0] != "{}" &&
           arrow.param_bindings.empty() && arrow.param_pattern.empty();
}

ExprPtr Parser::desugar_for_each(ExprPtr call) {
    Expr& arrow = *call->operands[1];
    ExprPtr values = std::move(call->operands[0]);
    values->text = "values";
    std::vector<ExprPtr> operands;
    operands.push_back(std::move(values));
    ExprPtr source = make_operator(ExprKind::Call, call->span.offset, {}, std::move(operands));
    if (!source) {
        return nullptr;
    }
    source->span = call->span;
    ExprPtr body = make_expr(ExprKind::Block, arrow.span.offset);
    body->span = arrow.span;
    for (ExprPtr& statement : arrow.operands) {
        if (!returns_to_continue(*statement, false)) {
            fail("TESSERA_JSX_SUBSET_STATEMENT",
                 "a `forEach` callback has no value to return, and a `return` inside a nested loop "
                 "cannot leave the outer callback",
                 statement->span, "guard the statements with `if`");
            return nullptr;
        }
        body->operands.push_back(std::move(statement));
    }
    auto loop = std::make_unique<Expr>();
    loop->kind = ExprKind::ForOf;
    loop->span = call->span;
    loop->text = arrow.params[0];
    loop->operands.push_back(std::move(source));
    loop->operands.push_back(std::move(body));
    if (!finish_node(*loop->operands[1]) || !finish_node(*loop)) {
        return nullptr;
    }
    return loop;
}

// `{ a, b: c }` of a handler `const` or loop head, appended to `out` as one `const` per name over
// `source`. No rest, default or nesting: each would need a value the IR does not have.
bool Parser::parse_object_binding(std::vector<std::pair<std::string, std::string>>& names,
                                  std::vector<Span>& spans) {
    const Span open = cur_.span;
    advance(LexMode::Code); // past `{`
    while (!fatal_ && cur_.kind == TokenKind::Identifier) {
        std::string field(cur_.text);
        Span span = cur_.span;
        std::string local = field;
        advance(LexMode::Code);
        if (at_punct(":")) {
            advance(LexMode::Code);
            if (cur_.kind != TokenKind::Identifier) {
                break;
            }
            local = std::string(cur_.text);
            span = cur_.span;
            advance(LexMode::Code);
        }
        names.emplace_back(std::move(field), std::move(local));
        spans.push_back(span);
        if (!at_punct(",")) {
            break;
        }
        advance(LexMode::Code);
    }
    if (fatal_ || names.empty() || !at_punct("}")) {
        if (!fatal_) {
            fail("TESSERA_JSX_SUBSET_STATEMENT",
                 "a destructured binding lists field names, with `field: name` to rename; no rest, "
                 "default or nested pattern",
                 open, "bind each field with `const`");
        }
        return false;
    }
    advance(LexMode::Code); // past `}`
    return true;
}

bool Parser::append_field_consts(const Expr* source,
                                 const std::vector<std::pair<std::string, std::string>>& names,
                                 const std::vector<Span>& spans, std::vector<ExprPtr>& out) {
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (keep_entry_patterns_) {
            // The source analysis wants declarations where the names are written and each
            // source read once; the value shape does not matter, since nothing is lowered.
            auto declared = std::make_unique<Expr>();
            declared->kind = ExprKind::Const;
            declared->text = names[i].second;
            declared->span = spans[i];
            if (i == 0 && source != nullptr) {
                declared->operands.push_back(internal::clone_expr(*source));
            }
            if (!finish_node(*declared)) {
                return false;
            }
            out.push_back(std::move(declared));
            continue;
        }
        auto read = std::make_unique<Expr>();
        read->kind = ExprKind::Member;
        read->text = names[i].first;
        read->span = spans[i];
        read->operands.push_back(internal::clone_expr(*source));
        auto bound = std::make_unique<Expr>();
        bound->kind = ExprKind::Const;
        bound->text = names[i].second;
        bound->span = spans[i];
        if (!finish_node(*read)) {
            return false;
        }
        bound->operands.push_back(std::move(read));
        if (!finish_node(*bound)) {
            return false;
        }
        out.push_back(std::move(bound));
    }
    return true;
}

bool Parser::parse_const_object_pattern(std::vector<ExprPtr>& out) {
    std::vector<std::pair<std::string, std::string>> names;
    std::vector<Span> spans;
    if (!parse_object_binding(names, spans) || !expect_punct("=", LexMode::Code)) {
        return false;
    }
    ExprPtr source = parse_expr();
    if (!source) {
        return false;
    }
    if (!is_plain_reference(*source)) {
        fail("TESSERA_JSX_SUBSET_STATEMENT",
             "a destructured `const` reads a name or a member, because it is read once per field",
             source->span, "bind the value with `const` first");
        return false;
    }
    return append_field_consts(source.get(), names, spans, out);
}

// One statement of a handler block or branch, appended to `out`: one node, except a destructured
// `const`, which is one per field. Records whether the statement needs a `;`.
bool Parser::parse_statement_into(std::vector<ExprPtr>& out) {
    const bool compiled = tier_ != Tier::Interpreted;
    // The source analysis indexes the statements as written.
    const bool rewrite = compiled && !keep_entry_patterns_;
    if ((compiled || script_) && cur_.is_keyword("const")) {
        Checkpoint saved = checkpoint();
        advance(LexMode::Code);
        if (at_punct("{")) {
            last_statement_self_terminating_ = false;
            return parse_const_object_pattern(out);
        }
        restore(std::move(saved));
    }
    const std::size_t outer = statement_begin_;
    statement_begin_ = cur_.span.offset;
    ExprPtr statement = parse_block_statement();
    statement_begin_ = outer;
    if (!statement) {
        return false;
    }
    last_statement_self_terminating_ =
        statement->kind == ExprKind::If || statement->kind == ExprKind::Try ||
        statement->kind == ExprKind::ForOf || statement->kind == ExprKind::AsyncFunction ||
        ((compiled || script_) && statement->kind == ExprKind::Switch) ||
        statement->kind == ExprKind::Loop ||
        (script_ && statement->kind == ExprKind::Const && !statement->operands.empty() &&
         statement->operands[0]->kind == ExprKind::Arrow && !statement->operands[0]->text.empty());
    if ((rewrite || script_) && statement->kind == ExprKind::Switch) {
        statement = desugar_switch(*statement);
    } else if (rewrite && is_for_each_statement(*statement)) {
        statement = desugar_for_each(std::move(statement));
    }
    if (!statement) {
        return false;
    }
    out.push_back(std::move(statement));
    return true;
}

} // namespace tessera::compiler::jsx
