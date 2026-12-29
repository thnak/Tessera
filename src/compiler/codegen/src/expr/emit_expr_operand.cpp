// SPDX-License-Identifier: MIT

// Operand typing for expression emission (issues #1250 and #1745). `+` concatenates when either
// operand is a string, and the emitter needs to know that without re-deriving the declared types;
// one predicate lives here so `emit_expr.cpp` keeps its line budget for the emitters themselves.

#include "core/emit_common.hpp"
#include "emit_expr.hpp"
#include "value_ops.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

const LocalBinding* key_target(const ir::Expr& expr, const LocalBindings& locals) {
    const LocalBinding* local =
        expr.kind == ir::ExprKind::Ref ? find_local(locals, expr.id) : nullptr;
    return local != nullptr && local->ir_type == "KeyTarget" ? local : nullptr;
}

} // namespace

std::string nullable_field_error(std::string_view id) {
    std::string name(id.substr(id.find("::") == std::string_view::npos ? 0 : id.find("::") + 2));
    std::string chained = name;
    chained.replace(chained.find('.'), 1, "?.");
    return "`" + name + "` reads a field of a value that may be null; write `" + chained +
           "` (with `?? fallback` where a value is needed), or read it inside a check that the "
           "value is there (`if (value)`, `value && ...`)";
}

std::optional<ExprEmission> emit_special_equality(const ir::Expr& expr,
                                                  const ir::Component& component,
                                                  const LocalBindings& locals,
                                                  std::span<const ir::RecordType> records) {
    if (expr.op != "==" && expr.op != "!=") {
        return std::nullopt;
    }
    const bool negated = expr.op == "!=";
    // `e.key == "Escape"` (issue #236): the C++ payload carries a key code, not the W3C string, so
    // the comparison goes through `key_is`.
    for (std::size_t side = 0; side < 2; ++side) {
        const ir::Expr& key = *expr.operands[side];
        const ir::Expr& name = *expr.operands[1 - side];
        const LocalBinding* local =
            key.kind == ir::ExprKind::Ref ? find_local(locals, key.id) : nullptr;
        if (local == nullptr || local->ir_type != "KeyName") {
            continue;
        }
        const auto* text =
            name.kind == ir::ExprKind::Literal ? std::get_if<std::string>(&name.literal) : nullptr;
        if (text == nullptr) {
            return ExprEmission{"", "`" + key.id + "` can only be compared with a string literal"};
        }
        return ExprEmission{std::string(negated ? "(!" : "(") + "tessera::ui::key_is(" +
                                local->cpp + ", " + escape_string(*text) + "))",
                            {}};
    }
    // `e.target === e.currentTarget`: the payload records whether the handler's node is the
    // event's target.
    const LocalBinding* left_node = key_target(*expr.operands[0], locals);
    const LocalBinding* right_node = key_target(*expr.operands[1], locals);
    if (left_node != nullptr && right_node != nullptr && left_node != right_node &&
        left_node->cpp == right_node->cpp) {
        return ExprEmission{std::string(negated ? "(!" : "(") + left_node->cpp + ".at_target)", {}};
    }
    // A nullable value against `null`. A member read counts: an optional member's declared type
    // does not say so, and no other member compares with `null`.
    for (std::size_t side = 0; side < 2; ++side) {
        const ir::Expr& value = *expr.operands[side];
        const ir::Expr& other = *expr.operands[1 - side];
        if (other.kind != ir::ExprKind::Literal ||
            !std::holds_alternative<ir::Null>(other.literal)) {
            continue;
        }
        const bool member =
            value.kind == ir::ExprKind::Ref && value.id.find('.') != std::string::npos;
        if (value.kind != ir::ExprKind::OptionalField && !member &&
            !expr_ir_type_string(value, component, records, locals).starts_with("optional<")) {
            continue;
        }
        ExprEmission emitted = emit_expr(value, component, locals, records);
        if (!emitted.error.empty()) {
            return emitted;
        }
        return ExprEmission{"(" + emitted.text + (negated ? " != " : " == ") + "std::nullopt)", {}};
    }
    return std::nullopt;
}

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
    if (leaf_present(expr)) {
        const std::string type = expr_ir_type_string(expr, component, {}, locals);
        if (!type.empty()) {
            return type == "string" || type == "color";
        }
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
