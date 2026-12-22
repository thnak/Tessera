// SPDX-License-Identifier: MIT

// Operand typing for expression emission (issues #1250 and #1745). `+` concatenates when either
// operand is a string, and the emitter needs to know that without re-deriving the declared types;
// one predicate lives here so `emit_expr.cpp` keeps its line budget for the emitters themselves.

#include "value_ops.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {

// True when `expr` is a string in generated C++, for the `+` concatenation case (issues #1250 and
// #1745): a string literal, a template or catalog message (both already `std::string`), a
// reference whose declared text family is `String`, or a nested `+` with a text side (the
// left-associative chain `"[" + toInt(x) + "]"` — the inner Binary's type is decided by its own
// operands, so the outer one must see it as text). Anything else may be a number, and `+` there
// is arithmetic.
bool string_operand(const ir::Expr& expr, const ir::Component& component,
                    const LocalBindings& locals) {
    if (expr.kind == ir::ExprKind::Literal) {
        return std::get_if<std::string>(&expr.literal) != nullptr;
    }
    if (expr.kind == ir::ExprKind::Template || expr.kind == ir::ExprKind::Message) {
        return true;
    }
    if (expr.kind == ir::ExprKind::Binary && expr.op == "+" && expr.operands.size() == 2 &&
        expr.operands[0] && expr.operands[1]) {
        return string_operand(*expr.operands[0], component, locals) ||
               string_operand(*expr.operands[1], component, locals);
    }
    if (expr.kind == ir::ExprKind::Conditional && expr.operands.size() == 3 && expr.operands[1] &&
        expr.operands[2]) {
        // A conditional of two string branches is a string: `"tsr-a " + (c ? "x" : "y")` formats
        // the literal side only because this predicate sees the whole right operand as text.
        return string_operand(*expr.operands[1], component, locals) &&
               string_operand(*expr.operands[2], component, locals);
    }
    if (expr.kind != ir::ExprKind::Ref) {
        return false;
    }
    for (const LocalBinding& local : locals) {
        if (local.name == expr.id) {
            return local.ir_type == "string" || local.ir_type == "color";
        }
    }
    // A component cell (`state::`, `prop::`, `anim::`, `env::`, a record member). The declared
    // family covers the base and the record member path; no record table is needed for the cell's
    // own type, which is what a concatenated prop is.
    return declared_text_type(component, {}, expr.id) == TextValueType::String;
}

bool char_pointer_text(const ir::Expr& expr) {
    if (expr.kind == ir::ExprKind::Literal) {
        return std::get_if<std::string>(&expr.literal) != nullptr;
    }
    return expr.kind == ir::ExprKind::Conditional && expr.operands.size() == 3 &&
           expr.operands[1] && expr.operands[2] && char_pointer_text(*expr.operands[1]) &&
           char_pointer_text(*expr.operands[2]);
}

std::string condition_text(const ir::Expr& expr, std::string text) {
    if (expr.kind != ir::ExprKind::Binary || expr.op != "==" || !text.starts_with('(')) {
        return text;
    }
    // Only a pair that encloses the whole text goes: `(a) == (b)` keeps both.
    int depth = 0;
    char quote = '\0';
    for (std::size_t at = 0; at < text.size(); ++at) {
        const char c = text[at];
        if (quote != '\0') {
            if (c == '\\') {
                ++at;
            } else if (c == quote) {
                quote = '\0';
            }
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '(') {
            ++depth;
        } else if (c == ')' && --depth == 0) {
            return at + 1 == text.size() ? text.substr(1, text.size() - 2) : text;
        }
    }
    return text;
}

} // namespace tessera::compiler::codegen::internal
