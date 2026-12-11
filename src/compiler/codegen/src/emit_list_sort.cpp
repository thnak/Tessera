// SPDX-License-Identifier: MIT

// Issue #1625: `list.sort(...)`, split from emit_expr.cpp when that file reached the 500-line hard
// limit. The helpers in `tessera/ui/scene/list_ops.hpp` copy the list before sorting, so the source
// is never mutated, and the comparator's bindings are real C++ locals like a filter's item.

#include "codegen_internal.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

ExprEmission fail(std::string message) {
    return ExprEmission{"", std::move(message)};
}

} // namespace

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
    inner.push_back(LocalBinding{expr.id, expr.id, "string"});
    if (expr.op == "less") {
        if (expr.id2.empty()) {
            return fail("a list sort comparator needs a second item");
        }
        inner.push_back(LocalBinding{expr.id2, expr.id2, "string"});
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
