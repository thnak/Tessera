// SPDX-License-Identifier: MIT

// The conditional / optional-field / coalesce tail of `emit_expr` (ADR-066 item 1), split out
// of `emit_expr.cpp` at its size budget. `emit_expr` dispatches here for these four kinds; every
// other kind stays in the main switch.

#include "emit_expr.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

ExprEmission fail(std::string message) {
    return ExprEmission{"", std::move(message)};
}

} // namespace

ExprEmission emit_expr_tail(const ir::Expr& expr, const ir::Component& component,
                            const LocalBindings& locals, std::span<const ir::RecordType> records) {
    switch (expr.kind) {
    case ir::ExprKind::Conditional: {
        if (expr.operands.size() != 3 || !expr.operands[0] || !expr.operands[1] ||
            !expr.operands[2]) {
            return fail("a conditional needs three operands");
        }
        ExprEmission test = emit_expr(*expr.operands[0], component, locals, records);
        ExprEmission then_value = emit_expr(*expr.operands[1], component, locals, records);
        ExprEmission else_value = emit_expr(*expr.operands[2], component, locals, records);
        if (!test.error.empty()) {
            return test;
        }
        if (!then_value.error.empty()) {
            return then_value;
        }
        if (!else_value.error.empty()) {
            return else_value;
        }
        return ExprEmission{
            "(" + test.text + " ? " + then_value.text + " : " + else_value.text + ")", {}};
    }
    case ir::ExprKind::OptionalField: {
        // ADR-066 item 1: `a?.b` over an `optional<T>`. The generated C++ is the same shape the
        // evaluator implements: an absent base yields an empty optional, a present one yields the
        // field. `std::optional` has no member access, so the presence test is written out.
        if (expr.operands.size() != 1 || !expr.operands[0]) {
            return fail("an optional field access needs one operand");
        }
        ExprEmission base = emit_expr(*expr.operands[0], component, locals, records);
        if (!base.error.empty()) {
            return base;
        }
        // The result is `std::optional<field>` whether the member is itself optional or not:
        // CTAD wraps a plain member and leaves an optional one as it is.
        const std::string field = base.text + "->" + expr.id;
        const std::string text = "(" + base.text + ".has_value() ? std::optional(" + field +
                                 ") : decltype(std::optional(" + field + "))())";
        return ExprEmission{text, {}};
    }
    case ir::ExprKind::Coalesce: {
        // ADR-066 item 1: `a ?? b`. `value_or` is the direct spelling, but it evaluates the
        // fallback eagerly; the conditional keeps the short-circuit the evaluator has, so a
        // fallback with a side effect (a call) behaves the same in both.
        if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
            return fail("a coalesce needs two operands");
        }
        ExprEmission value = emit_expr(*expr.operands[0], component, locals, records);
        if (!value.error.empty()) {
            return value;
        }
        // `list ?? []`: the empty literal has no element type of its own, so it is the value's.
        const ir::Expr& other = *expr.operands[1];
        ExprEmission fallback =
            other.kind == ir::ExprKind::Array && other.operands.empty()
                ? ExprEmission{"std::remove_cvref_t<decltype(*" + value.text + ")>{}", {}}
                : emit_expr(other, component, locals, records);
        if (!fallback.error.empty()) {
            return fallback;
        }
        const std::string text =
            "(" + value.text + ".has_value() ? *" + value.text + " : " + fallback.text + ")";
        return ExprEmission{text, {}};
    }
    default:
        return fail("unsupported expression kind");
    }
}

} // namespace tessera::compiler::codegen::internal
