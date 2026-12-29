// SPDX-License-Identifier: MIT

// Initializer-position expression emission (array and record initial values), split from
// emit_expr.cpp.

#include "core/codegen_internal.hpp"
#include "emit_expr.hpp"
#include "value_ops.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

ExprEmission fail(std::string message) {
    return ExprEmission{"", std::move(message)};
}

} // namespace

ExprEmission emit_initializer_expr(const ir::Expr& expr, const ir::Component& component,
                                   std::span<const ir::RecordType> records) {
    if (expr.kind == ir::ExprKind::Call && expr.id == "mapOf") {
        return emit_map_initializer(expr, component, {}, records);
    }
    if (expr.kind != ir::ExprKind::Array) {
        // A record value is an initializer form too (`Size{.w = 1}`), never a bare expression.
        return emit_expr(expr, component, {}, records);
    }
    std::string text = "{";
    for (std::size_t i = 0; i < expr.operands.size(); ++i) {
        if (!expr.operands[i]) {
            return fail("an array initial has a missing element");
        }
        const ExprEmission element = emit_expr(*expr.operands[i], component, {}, records);
        if (!element.error.empty()) {
            return element;
        }
        if (i != 0) {
            text += ", ";
        }
        text += element.text;
    }
    text += "}";
    return ExprEmission{std::move(text), {}};
}

ExprEmission emit_array(const ir::Expr& expr, const ir::Component& component,
                        const LocalBindings& locals, std::span<const ir::RecordType> records) {
    const std::string_view constant = ir::constant_list_element(expr);
    if (!constant.empty()) {
        std::optional<std::string> type = cpp_type("list<" + std::string(constant) + ">", records);
        // Rows of one record: the struct is named as the record is, and some loop-source callers
        // hold no record table.
        if (!type && expr.operands.front()->kind == ir::ExprKind::Record) {
            type = "std::vector<" + std::string(constant) + ">";
        }
        const ExprEmission values = emit_initializer_expr(expr, component, records);
        if (!type) {
            return fail("an array literal has no C++ list type");
        }
        if (!values.error.empty()) {
            return values;
        }
        // One shared list for every instance, built on first use.
        return ExprEmission{"([]() -> const " + *type + "& { static const " + *type + " values" +
                                values.text + "; return values; }())",
                            {}};
    }
    std::string element;
    std::string items;
    for (const ir::ExprPtr& operand : expr.operands) {
        if (!operand) {
            return fail("an array literal has a missing element");
        }
        const std::string type = expr_ir_type_owned(*operand, component, records, locals);
        if (type.empty() || (!element.empty() && element != type)) {
            return fail("an array literal in an expression position needs elements of one type");
        }
        element = type;
        const ExprEmission value = emit_expr(*operand, component, locals, records);
        if (!value.error.empty()) {
            return value;
        }
        items += (items.empty() ? "" : ", ") + value.text;
    }
    const std::optional<std::string> type = cpp_type("list<" + element + ">", records);
    if (element.empty() || !type) {
        return fail("an array literal in an expression position needs elements of one type");
    }
    return ExprEmission{*type + "{" + items + "}", {}};
}

std::string list_item_param(const std::string& name, const std::string& body) {
    return (body.find(name) == std::string::npos ? "[[maybe_unused]] const auto& "
                                                 : "const auto& ") +
           name;
}

} // namespace tessera::compiler::codegen::internal
