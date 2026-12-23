// SPDX-License-Identifier: MIT

// `switch`: the parse shared by the reducer form (ADR-066 item 4) and the handler form, and the
// handler form's rewrite to `if`/`else` (issue #1533).

#include "hook_expansion_internal.hpp"
#include "parser_internal.hpp"

#include <utility>
#include <vector>

namespace tessera::compiler::jsx {

namespace {

// Whether a clause's statements leave the switch by themselves.
bool leaves(const Expr& block) {
    if (block.operands.empty()) {
        return false;
    }
    const Expr& last = *block.operands.back();
    if (last.kind == ExprKind::Return ||
        (last.kind == ExprKind::BreakContinue && last.text == "continue")) {
        return true;
    }
    return last.kind == ExprKind::If && last.operands.size() == 3 && leaves(*last.operands[1]) &&
           (last.operands[2]->kind == ExprKind::Block ? leaves(*last.operands[2]) : false);
}

bool is_literal_label(const Expr& label) {
    if (label.kind == ExprKind::Unary && label.text == "-" && label.operands.size() == 1) {
        return label.operands[0] && label.operands[0]->kind == ExprKind::Number;
    }
    return label.kind == ExprKind::Number || label.kind == ExprKind::String ||
           label.kind == ExprKind::Boolean;
}

} // namespace

// A handler's `switch` as the `if`/`else if` chain that means the same, so every later pass sees
// forms it already has. Consecutive empty cases share one branch; every other clause ends in
// `break`, `return` or `continue` (the last one may just end); `default` is the final `else`.
ExprPtr Parser::desugar_switch(Expr& node) {
    std::vector<SwitchClause> clauses = std::move(switch_clauses_);
    switch_clauses_.clear();
    Expr& subject = *node.operands[0];
    if (!is_plain_reference(subject)) {
        fail("TESSERA_JSX_SUBSET_STATEMENT",
             "a handler `switch` reads a name or a member (`e.key`), because the value is compared "
             "once per `case`",
             subject.span, "bind it with `const` first");
        return nullptr;
    }
    struct Branch {
        ExprPtr condition;
        ExprPtr body;
    };
    std::vector<Branch> branches;
    ExprPtr fallback;
    ExprPtr pending; // the labels of the empty cases waiting for a body
    for (std::size_t i = 0; i < clauses.size(); ++i) {
        ExprPtr block = std::move(node.operands[i + 1]);
        ExprPtr label;
        if (clauses[i].labelled) {
            label = std::move(block->operands.front());
            block->operands.erase(block->operands.begin());
            if (!is_literal_label(*label)) {
                fail("TESSERA_JSX_SUBSET_STATEMENT", "a handler `case` label is a literal",
                     label->span, "write the literal, or use `if`");
                return nullptr;
            }
        }
        const bool last = i + 1 == clauses.size();
        const bool empty = block->operands.empty() && !clauses[i].broke;
        if (!empty && !last && !clauses[i].broke && !leaves(*block)) {
            fail("TESSERA_JSX_SUBSET_STATEMENT", "a `case` that falls through is not supported",
                 block->span, "end it with `break` or `return`");
            return nullptr;
        }
        if (label) {
            const Span span = label->span;
            std::vector<ExprPtr> operands;
            operands.push_back(internal::clone_expr(subject));
            operands.push_back(std::move(label));
            ExprPtr test = make_operator(ExprKind::Binary, span.offset, "===", std::move(operands));
            if (test && pending) {
                std::vector<ExprPtr> either;
                either.push_back(std::move(pending));
                either.push_back(std::move(test));
                test = make_operator(ExprKind::Binary, span.offset, "||", std::move(either));
            }
            if (!test) {
                return nullptr;
            }
            test->span = span;
            pending = std::move(test);
        }
        if (empty && !last) {
            continue;
        }
        if (clauses[i].labelled) {
            branches.push_back({std::move(pending), std::move(block)});
        } else {
            pending.reset(); // `case x: default:` is the default
            fallback = std::move(block);
        }
    }
    if (branches.empty()) {
        fail("TESSERA_JSX_SUBSET_STATEMENT", "a handler `switch` needs a `case`", node.span,
             "write the statements without the `switch`");
        return nullptr;
    }
    ExprPtr chain = std::move(fallback);
    for (std::size_t i = branches.size(); i-- > 0;) {
        auto choice = std::make_unique<Expr>();
        choice->kind = ExprKind::If;
        choice->span = node.span;
        choice->operands.push_back(std::move(branches[i].condition));
        choice->operands.push_back(std::move(branches[i].body));
        if (chain) {
            choice->operands.push_back(std::move(chain));
        }
        if (!finish_node(*choice)) {
            return nullptr;
        }
        chain = std::move(choice);
    }
    return chain;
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
    // A `break` directly in a clause ends the clause; inside an `if` of it, it would have to
    // leave the switch from the middle, which the `if` chain cannot say (`parse_jump_statement`).
    const SwitchScope scope(*this);
    std::vector<SwitchClause> clauses;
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
            bool broke = false;
            ExprPtr body = parse_case_body(broke);
            if (!body) {
                return nullptr;
            }
            clauses.push_back({true, broke});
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
            bool broke = false;
            ExprPtr body = parse_case_body(broke);
            if (!body) {
                return nullptr;
            }
            clauses.push_back({false, broke});
            expr->operands.push_back(std::move(body));
            continue;
        }
        fail_unexpected("`case`, `default` or `}`");
        return nullptr;
    }
    if (!expect_punct("}", LexMode::Code)) {
        return nullptr;
    }
    switch_clauses_ = std::move(clauses);
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

// The statements of one `case`, up to the next `case`, `default` or the closing `}`, with or
// without braces around them. A `break` ends the case and is recorded, not kept as a statement:
// the reducer form returns from every case, and the handler form (parser_switch.cpp below) reads
// the flag to know that the clause does not fall through.
ExprPtr Parser::parse_case_body(bool& broke) {
    const std::uint32_t begin = cur_.span.offset;
    ExprPtr block = make_expr(ExprKind::Block, begin);
    const bool braced = at_punct("{");
    if (braced) {
        advance(LexMode::Code);
    }
    bool closed = false;
    while (!fatal_) {
        if (braced && !closed && at_punct("}")) {
            advance(LexMode::Code);
            closed = true;
            continue;
        }
        if (at_punct("}") || cur_.is_keyword("case") || cur_.is_keyword("default")) {
            break;
        }
        if (cur_.is_keyword("break")) {
            advance(LexMode::Code);
            if (at_punct(";")) {
                advance(LexMode::Code);
            }
            broke = true;
            continue;
        }
        if (broke || closed) {
            fail("TESSERA_JSX_SUBSET_STATEMENT",
                 "a statement after the end of a `case` is unreachable", cur_.span,
                 "move it before the `break`");
            return nullptr;
        }
        if (!parse_statement_into(block->operands)) {
            return nullptr;
        }
        if (at_punct(";")) {
            advance(LexMode::Code);
        }
    }
    if (braced && !closed) {
        fail_unexpected("`}`");
        return nullptr;
    }
    block->span = span_from(begin);
    return finish_node(*block) ? std::move(block) : nullptr;
}

} // namespace tessera::compiler::jsx
