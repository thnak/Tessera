// SPDX-License-Identifier: MIT

// Initializer-position expression emission (array and record initial values), split from
// emit_expr.cpp.

#include "core/codegen_internal.hpp"
#include "emit_expr.hpp"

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

ExprEmission emit_constant_list(const ir::Expr& expr, const ir::Component& component,
                                std::span<const ir::RecordType> records) {
    // Any other array literal is a state or prop initial value only, which has its own emitter.
    const std::optional<std::string> type =
        cpp_type("list<" + std::string(ir::constant_list_element(expr)) + ">", records);
    if (ir::constant_list_element(expr).empty() || !type) {
        return fail("an array literal in an expression position needs literals of one type");
    }
    const ExprEmission values = emit_initializer_expr(expr, component, records);
    if (!values.error.empty()) {
        return values;
    }
    // One shared list for every instance, built on first use.
    return ExprEmission{"([]() -> const " + *type + "& { static const " + *type + " values" +
                            values.text + "; return values; }())",
                        {}};
}

} // namespace tessera::compiler::codegen::internal
