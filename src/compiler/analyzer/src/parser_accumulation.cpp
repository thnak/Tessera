// SPDX-License-Identifier: MIT

// Constrained accumulating handler loop (ADR-111 item 2 follow-up, issue #1533):
//
//   let total = 0;
//   for (const x of rows) {
//     total += x;
//   }
//
// becomes a `const total = rows.reduce((total, x) => total + x, 0);` local, so the existing
// `listReduce` IR kind, evaluator and code generator carry the fold unchanged. Only a pure
// accumulator update (optionally under `if`/`else`, compounds `+= -= *= /= %=`, or `total = <pure
// expr>`) is folded; every other shape keeps a named rejection naming the supported form.

#include "parser_internal.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx {
namespace {

constexpr std::string_view kAccumulatorShape =
    "write `let total = 0; for (const x of rows) { total += x; }`, or "
    "`const total = rows.reduce((total, x) => total + x, 0)`";

bool is_accumulator_assignment(std::string_view op) {
    return op == "=" || op == "+=" || op == "-=" || op == "*=" || op == "/=" || op == "%=";
}

} // namespace

// The body of an accumulating loop as one fold expression over the accumulator and the loop
// item. `body` is the `Block` of the `for...of` body or an `else if` node. Reports the first
// unsupported shape and returns null; a pure `if`/`else` folds to a conditional whose branch
// expression is the other branch's accumulator value.
ExprPtr Parser::fold_accumulator_body(ExprPtr body, const std::string& accumulator,
                                      Span accumulator_span) {
    if (!body) {
        return nullptr;
    }
    if (body->kind == ExprKind::Block) {
        if (body->operands.size() != 1 || !body->operands[0]) {
            fail("TESSERA_JSX_SUBSET_MUTATION",
                 "an accumulating loop body updates only `" + accumulator +
                     "` once per iteration; other statements belong before or after the loop",
                 body->span, std::string(kAccumulatorShape));
            return nullptr;
        }
        return fold_accumulator_body(std::move(body->operands[0]), accumulator, accumulator_span);
    }
    if (body->kind == ExprKind::If) {
        if (body->operands.size() < 2 || body->operands.size() > 3 || !body->operands[0] ||
            !body->operands[1] || (body->operands.size() == 3 && !body->operands[2])) {
            fail("TESSERA_JSX_SUBSET_MUTATION",
                 "an accumulating `if` needs a condition and a branch", body->span,
                 std::string(kAccumulatorShape));
            return nullptr;
        }
        ExprPtr test = std::move(body->operands[0]);
        ExprPtr then_value =
            fold_accumulator_body(std::move(body->operands[1]), accumulator, accumulator_span);
        if (!then_value || fatal_) {
            return nullptr;
        }
        ExprPtr else_value;
        if (body->operands.size() == 3 && body->operands[2]) {
            else_value =
                fold_accumulator_body(std::move(body->operands[2]), accumulator, accumulator_span);
            if (!else_value || fatal_) {
                return nullptr;
            }
        } else {
            auto keep = std::make_unique<Expr>();
            keep->kind = ExprKind::Identifier;
            keep->text = accumulator;
            keep->span = accumulator_span;
            if (!finish_node(*keep)) {
                return nullptr;
            }
            else_value = std::move(keep);
        }
        auto conditional = std::make_unique<Expr>();
        conditional->kind = ExprKind::Conditional;
        conditional->text = "?:";
        conditional->span = body->span;
        conditional->operands.push_back(std::move(test));
        conditional->operands.push_back(std::move(then_value));
        conditional->operands.push_back(std::move(else_value));
        return finish_node(*conditional) ? std::move(conditional) : nullptr;
    }
    if (body->kind == ExprKind::Binary && is_accumulator_assignment(body->text) &&
        body->operands.size() == 2 && body->operands[0] && body->operands[1]) {
        const Expr& target = *body->operands[0];
        if (target.kind != ExprKind::Identifier || target.text != accumulator) {
            fail("TESSERA_JSX_SUBSET_MUTATION",
                 "an accumulating loop updates only the accumulator `" + accumulator +
                     "`; this "
                     "assignment updates another variable",
                 body->span, std::string(kAccumulatorShape));
            return nullptr;
        }
        if (body->text == "=") {
            return std::move(body->operands[1]);
        }
        ExprPtr left = std::move(body->operands[0]);
        ExprPtr right = std::move(body->operands[1]);
        auto folded = std::make_unique<Expr>();
        folded->kind = ExprKind::Binary;
        folded->text = body->text.substr(0, body->text.size() - 1);
        folded->span = body->span;
        folded->operands.push_back(std::move(left));
        folded->operands.push_back(std::move(right));
        return finish_node(*folded) ? std::move(folded) : nullptr;
    }
    fail("TESSERA_JSX_SUBSET_MUTATION",
         "an accumulating loop body updates only `" + accumulator +
             "` with `=` or `+=`/`-=`/`*=`/`/=`/`%=`; a call, `break`, `continue` or other "
             "mutation needs a separate loop or a native handler",
         body->span, std::string(kAccumulatorShape));
    return nullptr;
}

// Tries `let <name>[: T] = <init>; for (const <item> of <source>) <body>`. Returns false with
// the checkpoint restored when the tokens are not this shape, so the ordinary `let` rejection
// (with its hint naming this form) is reported; returns true when consumed or when an error was
// reported.
bool Parser::try_parse_accumulating_loop(std::vector<ExprPtr>& statements) {
    Checkpoint saved = checkpoint();
    const auto rewind = [&]() -> bool {
        if (fatal_) {
            return true; // keep the error the speculative parse reported
        }
        restore(std::move(saved));
        return false;
    };
    const std::uint32_t begin = cur_.span.offset;
    advance(LexMode::Code); // past `let`
    if (cur_.kind != TokenKind::Identifier) {
        return rewind();
    }
    std::string accumulator(cur_.text);
    const Span accumulator_span = cur_.span;
    advance(LexMode::Code);
    TypePtr annotation;
    if (at_punct(":")) {
        advance(LexMode::Code);
        annotation = parse_type_expr();
        if (!annotation) {
            return rewind();
        }
    }
    if (!at_punct("=")) {
        return rewind();
    }
    advance(LexMode::Code);
    ExprPtr initial = parse_expr();
    if (!initial) {
        return rewind();
    }
    if (!at_punct(";")) {
        return rewind();
    }
    advance(LexMode::Code); // past `;`
    if (!cur_.is_keyword("for")) {
        return rewind();
    }
    const std::uint32_t loop_begin = cur_.span.offset;
    advance(LexMode::Code); // past `for`
    if (!expect_punct("(", LexMode::Code)) {
        return true;
    }
    if (!cur_.is_keyword("const")) {
        fail("TESSERA_JSX_SUBSET_STATEMENT",
             "an accumulating loop declares its item with `const`: `for (const x of rows)`",
             cur_.span, std::string(kAccumulatorShape));
        return true;
    }
    advance(LexMode::Code); // past `const`
    if (cur_.kind != TokenKind::Identifier) {
        fail("TESSERA_JSX_SUBSET_STATEMENT", "a destructured loop item is not supported", cur_.span,
             "name the item and read its fields: `for (const row of rows) { ... row.id ... }`");
        return true;
    }
    std::string item(cur_.text);
    const Span item_span = cur_.span;
    advance(LexMode::Code);
    if (cur_.kind != TokenKind::Identifier || cur_.text != "of") {
        fail("TESSERA_JSX_SUBSET_STATEMENT",
             "`for...in` and a loop head without `of` are not supported", cur_.span,
             "write `for (const item of list)`");
        return true;
    }
    advance(LexMode::Code); // past `of`
    ExprPtr source = parse_expr();
    if (!source || !expect_punct(")", LexMode::Code)) {
        return true;
    }
    if (item == accumulator) {
        fail("TESSERA_JSX_SUBSET_MUTATION",
             "the loop item `" + item + "` shadows the accumulator `" + accumulator + "`",
             item_span, "use a distinct item name: `for (const x of rows)`");
        return true;
    }
    const std::string outer_accumulator = std::exchange(accumulator_name_, accumulator);
    ExprPtr loop_body;
    {
        const LoopScope loop_scope(*this);
        loop_body = parse_branch_block();
    }
    accumulator_name_ = outer_accumulator;
    if (!loop_body || fatal_) {
        return true;
    }
    ExprPtr fold = fold_accumulator_body(std::move(loop_body), accumulator, accumulator_span);
    if (!fold || fatal_) {
        return true;
    }
    // The `const` covers the whole `let ...; for ...` text; the synthetic reduction covers only the
    // loop, so the name sits between the declaration's start and its initializer (the analysis
    // index finds a const name there).
    const Span covered = span_from(begin);
    const Span loop = span_from(loop_begin);
    auto callee = std::make_unique<Expr>();
    callee->kind = ExprKind::Member;
    callee->text = "reduce";
    callee->span = loop;
    callee->operands.push_back(std::move(source));
    if (!finish_node(*callee)) {
        return true;
    }
    auto arrow = std::make_unique<Expr>();
    arrow->kind = ExprKind::Arrow;
    arrow->span = loop;
    arrow->params = {accumulator, std::move(item)};
    arrow->param_types.push_back(nullptr);
    arrow->param_types.push_back(nullptr);
    arrow->operands.push_back(std::move(fold));
    if (!finish_node(*arrow)) {
        return true;
    }
    auto reduction = std::make_unique<Expr>();
    reduction->kind = ExprKind::Call;
    reduction->span = loop;
    reduction->operands.push_back(std::move(callee));
    reduction->operands.push_back(std::move(arrow));
    reduction->operands.push_back(std::move(initial));
    if (!finish_node(*reduction)) {
        return true;
    }
    auto bound = std::make_unique<Expr>();
    bound->kind = ExprKind::Const;
    bound->text = accumulator;
    bound->span = covered;
    bound->type_annotation = std::move(annotation);
    bound->operands.push_back(std::move(reduction));
    if (!finish_node(*bound)) {
        return true;
    }
    statements.push_back(std::move(bound));
    return true;
}

} // namespace tessera::compiler::jsx
