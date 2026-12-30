// SPDX-License-Identifier: MIT

// Operators and postfix forms of docs/specs/jsx-subset-v1.md section 8.1. Operators the subset
// rejects are still parsed (maximal munch in the lexer, a precedence slot here) so the parser can
// report the specific section 12 code and keep finding independent errors.

#include "parser_internal.hpp"

#include <array>

namespace tessera::compiler::jsx {
namespace {

struct BinaryOperator {
    int precedence = 0; // 0: not a binary operator
    std::string_view code;
    std::string_view message;
    std::string_view suggestion;
};

constexpr std::string_view kOperatorCode = "TESSERA_JSX_SUBSET_OPERATOR";
constexpr std::string_view kNotAvailable = "not available in V1";

bool is_nullish(const Expr& expr) {
    return expr.kind == ExprKind::Null ||
           (expr.kind == ExprKind::Identifier && expr.text == "undefined");
}

BinaryOperator binary_operator(const Token& token) {
    if (token.kind == TokenKind::Keyword) {
        // Issue #1884: `key in map` is accepted for maps (lowered to `mapHas`); `instanceof`
        // stays an operator rejection.
        if (token.text == "in") {
            return {5, {}, {}, {}};
        }
        if (token.text == "instanceof") {
            return {5, kOperatorCode, "`instanceof` is not supported", kNotAvailable};
        }
        return {};
    }
    if (token.kind != TokenKind::Punct) {
        return {};
    }
    const std::string_view op = token.text;
    if (op == "||") {
        return {1, {}, {}, {}};
    }
    if (op == "&&") {
        return {2, {}, {}, {}};
    }
    if (op == "===" || op == "!==") {
        return {4, {}, {}, {}};
    }
    if (op == "==" || op == "!=") {
        return {4, "TESSERA_JSX_SUBSET_LOOSE_EQUALITY", "loose equality is not supported",
                op == "==" ? "use `===`" : "use `!==`"};
    }
    if (op == "<" || op == "<=" || op == ">" || op == ">=") {
        return {5, {}, {}, {}};
    }
    if (op == "+" || op == "-") {
        return {7, {}, {}, {}};
    }
    if (op == "*" || op == "/" || op == "%") {
        return {8, {}, {}, {}};
    }
    if (op == "??") {
        // ADR-066 item 1: `a ?? b` over an `optional<T>` is accepted and lowers to a conditional on
        // the optional's presence (ir-v1-expr.md section 4). It keeps `||`'s precedence, as in
        // JavaScript, so `a ?? b || c` groups as `a ?? (b || c)`.
        return {1, {}, {}, {}};
    }
    if (op == "|" || op == "^" || op == "&") {
        return {3, kOperatorCode, "bitwise operators are not supported", kNotAvailable};
    }
    if (op == "<<" || op == ">>" || op == ">>>") {
        return {6, kOperatorCode, "bitwise operators are not supported", kNotAvailable};
    }
    if (op == "**") {
        return {9, kOperatorCode, "`**` is not supported", kNotAvailable};
    }
    return {};
}

bool is_assignment(const Token& token) {
    static constexpr std::array<std::string_view, 16> kAssignments = {
        "=",   "+=",   "-=", "*=", "/=", "%=",  "**=", "<<=",
        ">>=", ">>>=", "&=", "|=", "^=", "&&=", "||=", "?\?="};
    if (token.kind != TokenKind::Punct) {
        return false;
    }
    for (const auto assignment : kAssignments) {
        if (token.text == assignment) {
            return true;
        }
    }
    return false;
}

} // namespace

ExprPtr Parser::make_expr(ExprKind kind, std::uint32_t begin) {
    auto expr = std::make_unique<Expr>();
    expr->kind = kind;
    expr->span = span_from(begin);
    return expr;
}

ExprPtr Parser::make_operator(ExprKind kind, std::uint32_t begin, std::string op,
                              std::vector<ExprPtr> operands) {
    auto expr = make_expr(kind, begin);
    expr->text = std::move(op);
    expr->operands = std::move(operands);
    return finish_node(*expr) ? std::move(expr) : nullptr;
}

ExprPtr Parser::parse_expr() {
    const DepthScope scope(*this);
    if (!scope.entered()) {
        return nullptr;
    }
    ExprPtr expr = parse_conditional();
    if (!expr || fatal_ || !is_assignment(cur_)) {
        return fatal_ ? nullptr : std::move(expr);
    }
    const std::uint32_t begin = expr->span.offset;
    std::string op(cur_.text);
    // Issue #1533: an accumulating loop body parses its accumulator update for the fold check
    // (parser_accumulation.cpp), which reports any other assignment itself.
    if (accumulator_name_.empty() && !script_) {
        report("TESSERA_JSX_SUBSET_MUTATION", "assignment `" + op + "` is not supported", cur_.span,
               "use `const` and state setters");
    }
    advance(LexMode::Code);
    ExprPtr value = parse_expr();
    if (!value) {
        return nullptr;
    }
    std::vector<ExprPtr> operands;
    operands.push_back(std::move(expr));
    operands.push_back(std::move(value));
    return make_operator(ExprKind::Binary, begin, std::move(op), std::move(operands));
}

ExprPtr Parser::parse_conditional() {
    ExprPtr test = parse_binary(1);
    if (!test || fatal_) {
        return fatal_ ? nullptr : std::move(test);
    }
    // `expr as T` (issue #1884): a TypeScript type assertion is type-level only, so it is parsed
    // (and its type checked for a supported spelling) and dropped, like `readonly`. `as const` only
    // narrows a type, so it is dropped without a trace.
    const std::uint32_t assertion_begin = test->span.offset;
    while (!fatal_ && (cur_.is_keyword("as") || (script_ && cur_.text == "satisfies"))) {
        advance(LexMode::Code);
        if (cur_.is_keyword("const")) {
            advance(LexMode::Code);
            continue;
        }
        TypePtr asserted = parse_type_expr();
        if (!asserted) {
            return nullptr;
        }
        // ADR-140 section 2: keep the assertion target so the rules pass can diagnose a checked
        // cast to a declared type in the compiled tier, and the interpreted lowering can emit the
        // runtime check. Common primitive assertions stay no-ops and are not dynamic features.
        // `as const` was handled above and never reaches this point.
        test->cast_type = std::move(asserted);
        test->span = span_from(assertion_begin);
    }
    if (!at_punct("?")) {
        return fatal_ ? nullptr : std::move(test);
    }
    const std::uint32_t begin = test->span.offset;
    advance(LexMode::Code);
    ++conditional_then_depth_;
    ExprPtr when_true = parse_expr();
    --conditional_then_depth_;
    if (!when_true || !expect_punct(":", LexMode::Code)) {
        return nullptr;
    }
    ExprPtr when_false = parse_expr();
    if (!when_false) {
        return nullptr;
    }
    std::vector<ExprPtr> operands;
    operands.push_back(std::move(test));
    operands.push_back(std::move(when_true));
    operands.push_back(std::move(when_false));
    return make_operator(ExprKind::Conditional, begin, "?:", std::move(operands));
}

ExprPtr Parser::parse_binary(int min_precedence) {
    ExprPtr lhs = parse_unary();
    while (lhs && !fatal_) {
        const BinaryOperator info = binary_operator(cur_);
        if (info.precedence == 0 || info.precedence < min_precedence) {
            break;
        }
        const std::uint32_t begin = lhs->span.offset;
        const Span at = cur_.span;
        std::string op(cur_.text);
        advance(LexMode::Code);
        ExprPtr rhs = parse_binary(info.precedence + 1);
        if (!rhs) {
            return nullptr;
        }
        // `x != null` and `x == null` (or `undefined`) mean what the strict forms mean over a
        // nullable value, so this one loose comparison is accepted (jsx-subset-v1.md section 8.2).
        const bool loose = op == "==" || op == "!=";
        if (!info.code.empty() && !(loose && (is_nullish(*lhs) || is_nullish(*rhs)))) {
            report(info.code, std::string(info.message), at, std::string(info.suggestion));
        }
        std::vector<ExprPtr> operands;
        operands.push_back(std::move(lhs));
        operands.push_back(std::move(rhs));
        lhs = make_operator(ExprKind::Binary, begin, std::move(op), std::move(operands));
    }
    return fatal_ ? nullptr : std::move(lhs);
}

ExprPtr Parser::parse_unary() {
    const DepthScope scope(*this);
    if (!scope.entered()) {
        return nullptr;
    }
    const std::uint32_t begin = cur_.span.offset;
    const std::string_view text = cur_.text;
    bool is_unary = false;
    if (cur_.kind == TokenKind::Punct) {
        if (text == "!" || text == "-" || text == "+") {
            is_unary = true;
        } else if (text == "++" || text == "--") {
            if (!script_) {
                report("TESSERA_JSX_SUBSET_MUTATION",
                       "`" + std::string(text) + "` is not supported", cur_.span,
                       "use `const` and state setters");
            }
            is_unary = true;
        } else if (text == "~") {
            report(kOperatorCode, "`~` is not supported", cur_.span, std::string(kNotAvailable));
            is_unary = true;
        }
    } else if (cur_.kind == TokenKind::Keyword) {
        if (text == "typeof") {
            // ADR-140 section 2: `typeof` is a narrowing operator of the interpreted tier only.
            if (tier_ == Tier::Compiled) {
                report("TESSERA_TIER_DYNAMIC_TYPEOF",
                       "`typeof` is a dynamic feature and is interpreted tier only", cur_.span,
                       "compile the unit for the interpreted tier (ADR-140)");
            } else {
                note_dynamic("typeof");
            }
            is_unary = true;
        } else if (text == "void" && void_allowed_) {
            is_unary = true;
        } else if (text == "void" || text == "delete") {
            if (!script_ || text != "delete") {
                report(kOperatorCode, "`" + std::string(text) + "` is not supported", cur_.span,
                       std::string(kNotAvailable));
            }
            is_unary = true;
        } else if (text == "await") {
            // ADR-104: `await` is the step boundary of a `useAsyncEffect` body; the analyzer
            // limits what it may await.
            if (!await_allowed_) {
                report("TESSERA_JSX_SUBSET_ASYNC", "`await` is not supported", cur_.span,
                       "use the async data primitives");
            }
            is_unary = true;
        }
    }
    if (!is_unary) {
        return parse_postfix();
    }
    std::string op(text);
    advance(LexMode::Code);
    ExprPtr operand = parse_unary();
    if (!operand) {
        return nullptr;
    }
    std::vector<ExprPtr> operands;
    operands.push_back(std::move(operand));
    return make_operator(ExprKind::Unary, begin, std::move(op), std::move(operands));
}

ExprPtr Parser::parse_postfix() {
    ExprPtr expr = parse_primary();
    while (expr && !fatal_) {
        const std::uint32_t begin = expr->span.offset;
        std::vector<ExprPtr> operands;
        std::vector<TypePtr> type_args;
        // `useX<...>(...)` hooks, `createContext<...>(...)` (ADR-066 item 5, issue #802) and the
        // zustand shim's `create<State>()(...)` (issue #1045) carry an explicit type argument, so
        // `<` here opens the type-argument list and `parse_call_type_args` rewinds when it is not
        // one. A `<` after any other expression is the less-than operator, which is why the
        // callee must be one of these names.
        // `r.json<T>()` (ADR-075) is the one member call that carries a type argument.
        const bool generic = at_punct("<") &&
                             ((expr->kind == ExprKind::Identifier &&
                               (expr->text.starts_with("use") || expr->text == "createContext" ||
                                expr->text == "create" || generic_callees_.contains(expr->text))) ||
                              (expr->kind == ExprKind::Member && expr->text == "json")) &&
                             parse_call_type_args(type_args);
        if (at_punct(".") || at_punct("?.")) {
            // ADR-066 item 1: `a?.b` over an `optional<T>` is accepted and lowers to a conditional
            // that yields the field or null (ir-v1-expr.md section 4). It is recorded as a Member
            // with the `?.` operator so the lowering can tell the two apart: a plain `.` on an
            // optional is still an error, because it would read a field of a value that may be
            // absent.
            const bool optional_chain = at_punct("?.");
            advance(LexMode::Code);
            // ADR-140 section 3.3 (#1798): `a?.[k]` in the interpreted tier is an optional index
            // read, kept as an OptionalMember with the `[]` operator and two operands.
            if (optional_chain && at_punct("[")) {
                if (tier_ != Tier::Interpreted) {
                    fail("TESSERA_JSX_SUBSET_MEMBER",
                         "optional index access is interpreted tier only", cur_.span);
                    return nullptr;
                }
                advance(LexMode::Code);
                ExprPtr key = parse_expr();
                if (!key || !expect_punct("]", LexMode::Code)) {
                    return nullptr;
                }
                operands.push_back(std::move(expr));
                operands.push_back(std::move(key));
                expr = make_operator(ExprKind::OptionalMember, begin, "[]", std::move(operands));
                continue;
            }
            // Reserved words are fine as property names: `row.type`.
            if (cur_.kind != TokenKind::Identifier && cur_.kind != TokenKind::Keyword) {
                fail_unexpected("a property name");
                return nullptr;
            }
            std::string name(cur_.text);
            advance(LexMode::Code);
            if (!optional_chain && !value_namespaces_.empty() &&
                expr->kind == ExprKind::Identifier && value_namespaces_.contains(expr->text)) {
                expr = resolve_namespace_member(std::move(expr), std::move(name), begin);
                if (!expr) {
                    return nullptr;
                }
                continue;
            }
            if (!optional_chain && expr->kind == ExprKind::Identifier) {
                unresolved_member_reads_.insert(expr->text);
            }
            operands.push_back(std::move(expr));
            expr = make_operator(optional_chain ? ExprKind::OptionalMember : ExprKind::Member,
                                 begin, std::move(name), std::move(operands));
        } else if (generic || at_punct("(")) {
            const bool async_callee =
                expr->kind == ExprKind::Identifier && expr->text == "useAsyncEffect";
            const bool effect_callee =
                expr->kind == ExprKind::Identifier && expr->text == "useEffect";
            const bool then_callee = expr->kind == ExprKind::Member && expr->text == "then";
            const bool entries_map = tier_ != Tier::Interpreted && expr->kind == ExprKind::Member &&
                                     (expr->text == "map" || expr->text == "filter") &&
                                     expr->operands.size() == 1 && expr->operands[0] &&
                                     is_entry_source(*expr->operands[0]);
            operands.push_back(std::move(expr));
            advance(LexMode::Code);
            while (!fatal_ && !at_punct(")")) {
                async_arrow_allowed_ = async_callee && operands.size() == 1;
                effect_body_allowed_ = effect_callee && operands.size() == 1;
                allow_array_param_ = then_callee && operands.size() == 1 && at_punct("(");
                allow_entry_param_ = entries_map && operands.size() == 1 && at_punct("(");
                ExprPtr argument;
                if (at_punct("...")) {
                    // Issue #1884: `Math.max(...values)` keeps the spread as an argument node;
                    // lowering accepts it for the two extremum calls and rejects other spreads.
                    const std::uint32_t spread_begin = cur_.span.offset;
                    advance(LexMode::Code);
                    ExprPtr source = parse_expr();
                    if (source) {
                        argument = make_expr(ExprKind::Spread, spread_begin);
                        argument->operands.push_back(std::move(source));
                        if (!finish_node(*argument)) {
                            argument = nullptr;
                        }
                    }
                } else {
                    argument = parse_expr();
                }
                async_arrow_allowed_ = false;
                effect_body_allowed_ = false;
                allow_array_param_ = false;
                allow_entry_param_ = false;
                if (!argument) {
                    return nullptr;
                }
                operands.push_back(std::move(argument));
                if (!at_punct(",")) {
                    break;
                }
                advance(LexMode::Code);
            }
            if (!expect_punct(")", LexMode::Code)) {
                return nullptr;
            }
            if (entries_map && !rewrite_entries_map(operands)) {
                return nullptr;
            }
            expr = make_operator(ExprKind::Call, begin, {}, std::move(operands));
            if (expr) {
                expr->type_args = std::move(type_args);
                check_call_rules(*expr);
                if (!keep_entry_chain(*expr)) {
                    return nullptr;
                }
            }
        } else if (at_punct("[")) {
            const Span bracket = cur_.span;
            advance(LexMode::Code);
            ExprPtr index = parse_expr();
            if (!index || !expect_punct("]", LexMode::Code)) {
                return nullptr;
            }
            // Issue #1610 (ADR-134): `list[i]` reads a list element and `record[key]` a
            // `Record<string, T>` (ADR-111 item 4); the lowering tells them apart by the declared
            // type. A number literal index must be a whole number, as a list position is.
            if (index->kind == ExprKind::Number &&
                (index->text.find_first_of(".eE") != std::string::npos || index->number < 0)) {
                report("TESSERA_JSX_SUBSET_MEMBER", "a list index is a whole number", bracket,
                       "write a non-negative integer, or an `int` expression");
            }
            operands.push_back(std::move(expr));
            operands.push_back(std::move(index));
            expr = make_operator(ExprKind::Member, begin, "[]", std::move(operands));
        } else if (at_punct("++") || at_punct("--")) {
            std::string op = "post" + std::string(cur_.text);
            if (!script_) {
                report("TESSERA_JSX_SUBSET_MUTATION",
                       "`" + std::string(cur_.text) + "` is not supported", cur_.span,
                       "use `const` and state setters");
            }
            advance(LexMode::Code);
            if (script_) {
                operands.push_back(std::move(expr));
                expr = make_operator(ExprKind::Unary, begin, std::move(op), std::move(operands));
            }
        } else if (script_ && at_punct("!")) {
            advance(LexMode::Code); // a non-null assertion is a type, and is dropped
        } else {
            break;
        }
    }
    return fatal_ ? nullptr : std::move(expr);
}

} // namespace tessera::compiler::jsx
