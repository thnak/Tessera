// SPDX-License-Identifier: MIT

// `[...a, x]` and `new Set(list)` (ADR-111 items 3 and 4) as C++ over `list_ops.hpp`, split from
// `emit_expr.cpp`, which is near the 500-line limit.

#include "codegen_internal.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::codegen::internal {

ExprEmission emit_list_concat(const ir::Expr& expr, const ir::Component& component,
                              const LocalBindings& locals,
                              std::span<const ir::RecordType> records) {
    if (expr.operands.empty()) {
        return ExprEmission{"", "a list concat needs at least one part"};
    }
    std::string text = "tessera::ui::concat_list(";
    for (std::size_t i = 0; i < expr.operands.size(); ++i) {
        const ir::ExprPtr& part = expr.operands[i];
        if (!part) {
            return ExprEmission{"", "a list concat part is missing"};
        }
        if (i != 0) {
            text += ", ";
        }
        if (part->kind != ir::ExprKind::Array) {
            const ExprEmission list = emit_expr(*part, component, locals, records);
            if (!list.error.empty()) {
                return list;
            }
            text += list.text;
            continue;
        }
        // An element part: its elements are the plain values of the array literal.
        text += "tessera::ui::list_items(";
        for (std::size_t j = 0; j < part->operands.size(); ++j) {
            if (!part->operands[j]) {
                return ExprEmission{"", "an array element is missing"};
            }
            const ExprEmission element = emit_expr(*part->operands[j], component, locals, records);
            if (!element.error.empty()) {
                return element;
            }
            text += (j == 0 ? "" : ", ") + element.text;
        }
        text += ")";
    }
    return ExprEmission{text + ")", {}};
}

} // namespace tessera::compiler::codegen::internal
