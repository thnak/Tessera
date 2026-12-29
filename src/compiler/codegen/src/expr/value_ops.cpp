// SPDX-License-Identifier: MIT

// Text value typing and the hash/append emission shared by apply_state() and the generated
// keyed-list item content pass (docs/design/compiler.md section 11).

#include "core/emit_common.hpp"
#include "emit_expr.hpp"
#include "value_ops.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {

// Defined below (and used by `dotted_text_type` and the loop-item path): the declared type of a
// record member.
std::string_view record_member_type(std::span<const ir::RecordType> records,
                                    std::string_view type_name, std::string_view name);
std::string_view declared_ir_type(const ir::Component& component, std::string_view id);

namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

} // namespace

// The text family of a loop local or a dotted read into one. Namespace scope (not the anonymous
// namespace above) because `value_expr_type.cpp`'s inference reads it too.
std::optional<TextValueType> local_text_type(const LocalBindings& locals, std::string_view id,
                                             std::span<const ir::RecordType> records) {
    if (const LocalBinding* local = find_local(locals, id)) {
        return text_value_type(local->ir_type);
    }
    // A record loop item read as `row.name` (issue #834): the field's declared type through the
    // module's record table, so a list of records can render `{row.name}`.
    const std::size_t dot = id.find('.');
    if (dot == std::string_view::npos) {
        return std::nullopt;
    }
    const LocalBinding* local = find_local(locals, id.substr(0, dot));
    if (local == nullptr) {
        return std::nullopt;
    }
    std::string_view type = local->ir_type;
    std::string_view rest = id.substr(dot + 1);
    while (!rest.empty()) {
        const std::size_t next = rest.find('.');
        const std::string_view name = next == std::string_view::npos ? rest : rest.substr(0, next);
        type = record_member_type(records, type, name);
        if (type.empty()) {
            return std::nullopt;
        }
        if (next == std::string_view::npos) {
            break;
        }
        rest = rest.substr(next + 1);
    }
    return text_value_type(type);
}

std::string list_element_ir_type(const ir::Expr& list, const ir::Component& component,
                                 std::span<const ir::RecordType> records,
                                 const LocalBindings& locals) {
    // A constant table names its element itself.
    if (const std::string_view constant = ir::constant_list_element(list); !constant.empty()) {
        return std::string(constant);
    }
    // Issue #1533: a mapped list's element type is built, so it comes from the owning walk; a
    // plain list's is a substring of its declared type, which the view walk already names.
    const std::string type = expr_ir_type_owned(list, component, records, locals);
    constexpr std::string_view kList = "list<";
    if (type.size() <= kList.size() + 1 || type.substr(0, kList.size()) != kList) {
        return {};
    }
    return type.substr(kList.size(), type.size() - kList.size() - 1);
}

bool printable_text_expression(const ir::Expr& expr, const ir::Component& component,
                               std::span<const ir::RecordType> records,
                               const LocalBindings& locals) {
    return infer_text_type(expr, component, records, locals).has_value();
}

bool emit_value_ops(CppWriter& writer, const ir::Expr& expr, const ir::Component& component,
                    std::span<const ir::RecordType> records, const LocalBindings& locals,
                    const std::string& hash_var, const std::string& append_target,
                    std::string& error) {
    const auto hash_literal = [&](std::string_view value) {
        // A bare string literal would bind the hash overload for bool (pointer conversion); wrap
        // it so the string_view overload is selected.
        writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", std::string_view(" +
                    std::string(value) + "));");
    };
    const auto append_line = [&](std::string_view value) {
        writer.line(append_target + " += " + std::string(value) + ";");
    };
    const auto emit_expression = [&](const ir::Expr& value) -> bool {
        ExprEmission emission = emit_expr(value, component, locals, records);
        if (!emission.error.empty()) {
            return fail(error, emission.error);
        }
        const std::optional<TextValueType> type = infer_type(value, component, records, locals);
        if (value.kind == ir::ExprKind::OptionalField) {
            // A bare `a?.b` is an optional in C++; an absent base prints as the zero value.
            const char* zero = type == TextValueType::String  ? "std::string()"
                               : type == TextValueType::Bool  ? "false"
                               : type == TextValueType::Float ? "0.0"
                                                              : "0";
            emission.text = emission.text + ".value_or(" + zero + ")";
        }
        if (!hash_var.empty()) {
            if (type == TextValueType::String) {
                writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                            ", std::string_view(" + emission.text + "));");
            } else {
                writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", " +
                            emission.text + ");");
            }
        } else {
            append_line("format_value(" + emission.text + ")");
        }
        return true;
    };

    if (expr.kind == ir::ExprKind::Template) {
        for (const ir::TemplatePart& part : expr.parts) {
            if (!part.expr) {
                const std::string literal = literal_text(ir::LiteralValue{part.text});
                if (!hash_var.empty()) {
                    hash_literal(literal);
                } else {
                    append_line(literal);
                }
                continue;
            }
            if (part.expr->kind == ir::ExprKind::Template ||
                part.expr->kind == ir::ExprKind::Conditional) {
                if (!emit_value_ops(writer, *part.expr, component, records, locals, hash_var,
                                    append_target, error)) {
                    return false;
                }
                continue;
            }
            if (!infer_type(*part.expr, component, records, locals)) {
                return fail(error, "a text interpolation has no printable C++ type");
            }
            if (!emit_expression(*part.expr)) {
                return false;
            }
        }
        return true;
    }
    if (expr.kind == ir::ExprKind::Conditional) {
        if (expr.operands.size() != 3 || !expr.operands[0] || !expr.operands[1] ||
            !expr.operands[2]) {
            return fail(error, "a conditional needs three operands");
        }
        const ExprEmission test = emit_expr(*expr.operands[0], component, locals, records);
        if (!test.error.empty()) {
            return fail(error, test.error);
        }
        if (!infer_type(*expr.operands[1], component, records, locals) ||
            !infer_type(*expr.operands[2], component, records, locals)) {
            return fail(error, "a text conditional has no printable C++ type");
        }
        std::string test_text = test.text;
        if (test_text.size() < 2 || test_text.front() != '(' || test_text.back() != ')') {
            test_text = "(" + test_text + ")";
        }
        writer.line("if " + test_text + " {");
        ++writer.indent;
        if (!emit_value_ops(writer, *expr.operands[1], component, records, locals, hash_var,
                            append_target, error)) {
            return false;
        }
        --writer.indent;
        writer.line("} else {");
        ++writer.indent;
        if (!emit_value_ops(writer, *expr.operands[2], component, records, locals, hash_var,
                            append_target, error)) {
            return false;
        }
        --writer.indent;
        writer.line("}");
        return true;
    }
    if (!infer_type(expr, component, records, locals)) {
        return fail(error, "a text interpolation has no printable C++ type");
    }
    return emit_expression(expr);
}

} // namespace tessera::compiler::codegen::internal
