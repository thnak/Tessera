// SPDX-License-Identifier: MIT

// Issue #1625: `list.sort(...)`, split from emit_expr.cpp when that file reached the 500-line hard
// limit. The helpers in `tessera/ui/scene/list_ops.hpp` copy the list before sorting, so the source
// is never mutated, and the comparator's bindings are real C++ locals like a filter's item.
// Issue #1610 (ADR-134): `list[i]` also lives here, over `list_at`/`list_at_or`/`list_member_or`.

#include "codegen_internal.hpp"
#include "value_ops.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

ExprEmission fail(std::string message) {
    return ExprEmission{"", std::move(message)};
}

// The zero value of its type: `list_at` returns that from one static, so the read allocates
// nothing.
bool is_zero_value(const ir::Expr& expr) {
    switch (expr.kind) {
    case ir::ExprKind::Literal:
        if (const auto* flag = std::get_if<bool>(&expr.literal)) {
            return !*flag;
        }
        if (const auto* whole = std::get_if<std::int64_t>(&expr.literal)) {
            return *whole == 0;
        }
        if (const auto* real = std::get_if<double>(&expr.literal)) {
            return *real == 0.0 && !std::signbit(*real);
        }
        if (const auto* text = std::get_if<std::string>(&expr.literal)) {
            return text->empty();
        }
        return false;
    case ir::ExprKind::Array:
        return expr.operands.empty();
    case ir::ExprKind::Record:
        for (const ir::RecordField& field : expr.fields) {
            if (!field.value || !is_zero_value(*field.value)) {
                return false;
            }
        }
        return true;
    default:
        return false;
    }
}

} // namespace

ExprEmission emit_list_index(const ir::Expr& expr, const ir::Component& component,
                             const LocalBindings& locals, std::span<const ir::RecordType> records) {
    if (expr.operands.size() != 3 || !expr.operands[0] || !expr.operands[1] || !expr.operands[2]) {
        return fail("a list index needs a list, an index and a fallback");
    }
    ExprEmission list = emit_expr(*expr.operands[0], component, locals, records);
    if (!list.error.empty()) {
        return list;
    }
    ExprEmission index = emit_expr(*expr.operands[1], component, locals, records);
    if (!index.error.empty()) {
        return index;
    }
    const std::string path = expr.id.empty() ? std::string() : "." + expr.id;
    if (is_zero_value(*expr.operands[2])) {
        return ExprEmission{"tessera::ui::list_at(" + list.text + ", " + index.text + ")" + path,
                            {}};
    }
    ExprEmission fallback = emit_expr(*expr.operands[2], component, locals, records);
    if (!fallback.error.empty()) {
        return fallback;
    }
    if (path.empty()) {
        return ExprEmission{"tessera::ui::list_at_or(" + list.text + ", " + index.text + ", " +
                                fallback.text + ")",
                            {}};
    }
    return ExprEmission{"tessera::ui::list_member_or(" + list.text + ", " + index.text +
                            ", [](const auto& element) -> const auto& { return element" + path +
                            "; }, " + fallback.text + ")",
                        {}};
}

ExprEmission emit_list_sort(const ir::Expr& expr, const ir::Component& component,
                            const LocalBindings& locals, std::span<const ir::RecordType> records) {
    if (expr.operands.empty() || expr.operands.size() > 2 || !expr.operands[0]) {
        return fail("a list sort needs a list and at most one comparator");
    }
    ExprEmission list = emit_expr(*expr.operands[0], component, locals, records);
    if (!list.error.empty()) {
        return list;
    }
    if (expr.op == "default") {
        return ExprEmission{"tessera::ui::sorted_list(" + list.text + ")", {}};
    }
    if (expr.operands.size() != 2 || !expr.operands[1] || expr.id.empty()) {
        return fail("a list sort comparator is missing");
    }
    LocalBindings inner = locals;
    std::string element = list_element_ir_type(*expr.operands[0], component, records, locals);
    if (element.empty()) {
        element = "string";
    }
    inner.push_back(LocalBinding{expr.id, expr.id, element});
    if (expr.op == "less") {
        if (expr.id2.empty()) {
            return fail("a list sort comparator needs a second item");
        }
        inner.push_back(LocalBinding{expr.id2, expr.id2, element});
    }
    ExprEmission value = emit_expr(*expr.operands[1], component, inner, records);
    if (!value.error.empty()) {
        return value;
    }
    if (expr.op == "key") {
        return ExprEmission{"tessera::ui::sort_by(" + list.text + ", [&](const auto& " + expr.id +
                                ") { return " + value.text + "; })",
                            {}};
    }
    if (expr.op == "less") {
        return ExprEmission{"tessera::ui::sort_list(" + list.text + ", [&](const auto& " + expr.id +
                                ", const auto& " + expr.id2 + ") { return " + value.text + "; })",
                            {}};
    }
    return fail("a list sort mode is `default`, `key` or `less`");
}

} // namespace tessera::compiler::codegen::internal
