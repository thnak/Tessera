// SPDX-License-Identifier: MIT

// Issue #1625: `list.sort(...)`, split from emit_expr.cpp when that file reached the 500-line hard
// limit. The helpers in `tessera/ui/scene/list_ops.hpp` copy the list before sorting, so the source
// is never mutated, and the comparator's bindings are real C++ locals like a filter's item.
// Issue #1610 (ADR-134): `list[i]` also lives here, over `list_at`/`list_at_or`/`list_member_or`.
// Issue #1533: the value forms of `.map` and `.reduce`
// (`map_list`/`map_list_indexed`/`reduce_list`) live here too, over the same header.

#include "emit_expr.hpp"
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

ExprEmission emit_list_map(const ir::Expr& expr, const ir::Component& component,
                           const LocalBindings& locals, std::span<const ir::RecordType> records) {
    // Issue #1533: `list.map(item => <value>)` in a value position. The element expression's
    // bindings are real C++ locals like a filter's item; the index, when the arrow names one, is
    // the element's `int32_t` position, exactly the evaluator's index value.
    if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1] || expr.id.empty() ||
        expr.id2 == expr.id) {
        return fail("a list map needs a list, an item name and an element expression");
    }
    ExprEmission list = emit_expr(*expr.operands[0], component, locals, records);
    if (!list.error.empty()) {
        return list;
    }
    LocalBindings inner = locals;
    std::string element = list_element_ir_type(*expr.operands[0], component, records, locals);
    if (element.empty()) {
        element = "string";
    }
    inner.push_back(LocalBinding{expr.id, expr.id, element});
    if (!expr.id2.empty()) {
        inner.push_back(LocalBinding{expr.id2, expr.id2, "int"});
    }
    ExprEmission value = emit_expr(*expr.operands[1], component, inner, records);
    if (!value.error.empty()) {
        return value;
    }
    // A literal is `const char*`; the list is one of strings.
    const bool literal = expr.operands[1]->kind == ir::ExprKind::Literal &&
                         std::holds_alternative<std::string>(expr.operands[1]->literal);
    const std::string body = literal ? "std::string(" + value.text + ")" : value.text;
    const std::string item = list_item_param(expr.id, body);
    if (expr.id2.empty()) {
        return ExprEmission{"tessera::ui::map_list(" + list.text + ", [&](" + item + ") { return " +
                                body + "; })",
                            {}};
    }
    return ExprEmission{"tessera::ui::map_list_indexed(" + list.text + ", [&](" + item +
                            ", std::int32_t " + expr.id2 + ") { return " + body + "; })",
                        {}};
}

ExprEmission emit_list_find_index(const ir::Expr& expr, const ir::Component& component,
                                  const LocalBindings& locals,
                                  std::span<const ir::RecordType> records) {
    // Issue #1884: `list.findIndex(item => <bool>)`. The predicate's item and optional index are
    // real C++ locals, as for a filter and a map.
    if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1] || expr.id.empty() ||
        expr.id2 == expr.id) {
        return fail("a list findIndex needs a list, an item name and a predicate");
    }
    ExprEmission list = emit_expr(*expr.operands[0], component, locals, records);
    if (!list.error.empty()) {
        return list;
    }
    LocalBindings inner = locals;
    std::string element = list_element_ir_type(*expr.operands[0], component, records, locals);
    if (element.empty()) {
        element = "string";
    }
    inner.push_back(LocalBinding{expr.id, expr.id, element});
    if (!expr.id2.empty()) {
        inner.push_back(LocalBinding{expr.id2, expr.id2, "int"});
    }
    ExprEmission predicate = emit_expr(*expr.operands[1], component, inner, records);
    if (!predicate.error.empty()) {
        return predicate;
    }
    if (expr.id2.empty()) {
        return ExprEmission{"tessera::ui::find_index_list(" + list.text + ", [&](const auto& " +
                                expr.id + ") { return " + predicate.text + "; })",
                            {}};
    }
    return ExprEmission{"tessera::ui::find_index_list_indexed(" + list.text + ", [&](const auto& " +
                            expr.id + ", std::int32_t " + expr.id2 + ") { return " +
                            predicate.text + "; })",
                        {}};
}

ExprEmission emit_list_reduce(const ir::Expr& expr, const ir::Component& component,
                              const LocalBindings& locals,
                              std::span<const ir::RecordType> records) {
    // Issue #1533: `list.reduce((acc, item) => <value>, init)`. The accumulator is a real C++
    // local of the fold lambda parameter, passed by value so it mutates across iterations; the
    // initial value expression is bound in the outer scope, as the evaluator evaluates it there.
    if (expr.operands.size() != 3 || !expr.operands[0] || !expr.operands[1] || !expr.operands[2] ||
        expr.id.empty() || expr.id2.empty() || expr.id2 == expr.id) {
        return fail("a list reduce needs a list, an accumulator name, an item name, an initial "
                    "value and a fold expression");
    }
    ExprEmission list = emit_expr(*expr.operands[0], component, locals, records);
    if (!list.error.empty()) {
        return list;
    }
    ExprEmission initial = emit_expr(*expr.operands[1], component, locals, records);
    if (!initial.error.empty()) {
        return initial;
    }
    LocalBindings inner = locals;
    std::string element = list_element_ir_type(*expr.operands[0], component, records, locals);
    if (element.empty()) {
        element = "string";
    }
    const std::string acc_type = expr_ir_type_string(*expr.operands[1], component, records, locals);
    inner.push_back(LocalBinding{expr.id, expr.id, acc_type.empty() ? "string" : acc_type});
    inner.push_back(LocalBinding{expr.id2, expr.id2, element});
    ExprEmission value = emit_expr(*expr.operands[2], component, inner, records);
    if (!value.error.empty()) {
        return value;
    }
    // A string accumulator needs a real `std::string` initial: a literal `""` would deduce `A`
    // as `const char*`, making `acc + "+"` pointer arithmetic and `acc == ""` a pointer compare.
    const std::string initial_text =
        acc_type == "string" ? "std::string(" + initial.text + ")" : initial.text;
    return ExprEmission{"tessera::ui::reduce_list(" + list.text + ", " + initial_text +
                            ", [&](auto " + expr.id + ", const auto& " + expr.id2 + ") { return " +
                            value.text + "; })",
                        {}};
}

} // namespace tessera::compiler::codegen::internal
