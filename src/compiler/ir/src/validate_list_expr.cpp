// SPDX-License-Identifier: MIT

// Expression checks for the list forms of docs/specs/ir-v1.md section 4 (filter, slice, concat,
// map, reduce, sort).

#include "validate_list_expr.hpp"

#include <cstddef>
#include <string>

namespace tessera::compiler::ir {

void validate_list_expr(ValidationContext& context, const ComponentScope& scope,
                        const LocalNames& locals, const Expr& expr_ref, const SourceSpan& where,
                        bool record_value_allowed) {
    const Expr* expr = &expr_ref;
    switch (expr->kind) {
    case ExprKind::ListFilter: {
        // ADR-066 item 3: `list.filter(item => <bool>)`. The item name is what the predicate binds,
        // so an empty one has nothing to bind, and the predicate is validated with the item as a
        // local — which is what makes `row.on` inside it resolve (issue #804). A filter's predicate
        // is an expression scope like a loop template's, so the list operand is validated with the
        // outer locals and the predicate with the inner ones.
        if (expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list filter needs an item name", where);
        }
        if (expr->operands.size() != 2) {
            context.report("TESSERA_IR_MALFORMED", "a list filter needs 2 operand(s)", where);
        }
        if (!expr->operands.empty() && expr->operands[0]) {
            require_expr(context, scope, locals, expr->operands[0].get(), where, "an operand",
                         record_value_allowed);
        }
        if (expr->operands.size() == 2 && !expr->id.empty() && expr->operands[1]) {
            LocalNames inner = locals;
            inner.push_back(expr->id);
            require_expr(context, scope, inner, expr->operands[1].get(), where,
                         "a filter predicate");
        }
        break;
    }
    case ExprKind::ListSlice:
        // ADR-066 item 3: `list.slice(start[, end])`. One or two bounds, and the list first.
        if (expr->operands.size() < 2 || expr->operands.size() > 3) {
            context.report("TESSERA_IR_MALFORMED",
                           "a list slice needs a list and one or two bounds", where);
        }
        for (const auto& operand : expr->operands) {
            require_expr(context, scope, locals, operand.get(), where, "a slice operand",
                         record_value_allowed);
        }
        break;
    case ExprKind::ListConcat:
        // ADR-111 item 3: `[...a, x]`. At least one part; each part is a list expression (an
        // element is a one-element `array`, so nothing else is a part).
        if (expr->operands.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list concat needs at least one part", where);
        }
        for (const auto& part : expr->operands) {
            require_expr(context, scope, locals, part.get(), where, "a concat part",
                         record_value_allowed);
        }
        break;
    case ExprKind::ListMap: {
        // Issue #1533: `list.map(item => <value>)` in a value position. Like a filter's item, the
        // bindings are an expression scope: the list is validated with the outer locals and the
        // element expression with `id` (and `id2`, the index, when named) bound. The two names
        // must differ, or the index would shadow the item.
        if (expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list map needs an item name", where);
        }
        if (!expr->id2.empty() && expr->id2 == expr->id) {
            context.report("TESSERA_IR_MALFORMED", "a list map's item and index are distinct names",
                           where);
        }
        if (expr->operands.size() != 2) {
            context.report("TESSERA_IR_MALFORMED", "a list map needs 2 operand(s)", where);
        }
        if (!expr->operands.empty() && expr->operands[0]) {
            require_expr(context, scope, locals, expr->operands[0].get(), where, "an operand");
        }
        if (expr->operands.size() == 2 && !expr->id.empty() && expr->operands[1]) {
            LocalNames inner = locals;
            inner.push_back(expr->id);
            if (!expr->id2.empty()) {
                inner.push_back(expr->id2);
            }
            require_expr(context, scope, inner, expr->operands[1].get(), where, "a map element",
                         record_value_allowed);
        }
        break;
    }
    case ExprKind::ListReduce: {
        // Issue #1533: `list.reduce((acc, item) => <value>, init)`. The list and the initial
        // value are validated with the outer locals; the fold expression with `id` (the
        // accumulator) and `id2` (the item) bound, which must be distinct names. There is no
        // index binding: the IR carries two binding fields, so a three-parameter arrow is
        // rejected at lowering.
        if (expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list reduce needs an accumulator name",
                           where);
        }
        if (expr->id2.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list reduce needs an item name", where);
        }
        if (!expr->id.empty() && !expr->id2.empty() && expr->id2 == expr->id) {
            context.report("TESSERA_IR_MALFORMED",
                           "a list reduce's accumulator and item are distinct names", where);
        }
        if (expr->operands.size() != 3) {
            context.report("TESSERA_IR_MALFORMED", "a list reduce needs 3 operand(s)", where);
        }
        for (std::size_t i = 0; i < expr->operands.size() && i < 2; ++i) {
            if (expr->operands[i]) {
                require_expr(context, scope, locals, expr->operands[i].get(), where,
                             i == 0 ? "an operand" : "a reduce initial value");
            }
        }
        if (expr->operands.size() == 3 && !expr->id.empty() && !expr->id2.empty() &&
            expr->operands[2]) {
            LocalNames inner = locals;
            inner.push_back(expr->id);
            inner.push_back(expr->id2);
            require_expr(context, scope, inner, expr->operands[2].get(), where, "a reduce fold");
        }
        break;
    }
    case ExprKind::ListFindIndex: {
        // Issue #1884: `list.findIndex(item[, index] => <bool>)`. Like map, the bindings are an
        // expression scope: the list is validated with the outer locals and the predicate with
        // `id` (and the optional index `id2`) bound.
        if (expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list findIndex needs an item name", where);
        }
        if (!expr->id2.empty() && expr->id2 == expr->id) {
            context.report("TESSERA_IR_MALFORMED",
                           "a list findIndex's item and index are distinct names", where);
        }
        if (expr->operands.size() != 2) {
            context.report("TESSERA_IR_MALFORMED", "a list findIndex needs 2 operand(s)", where);
        }
        if (!expr->operands.empty() && expr->operands[0]) {
            require_expr(context, scope, locals, expr->operands[0].get(), where, "an operand");
        }
        if (expr->operands.size() == 2 && !expr->id.empty() && expr->operands[1]) {
            LocalNames inner = locals;
            inner.push_back(expr->id);
            if (!expr->id2.empty()) {
                inner.push_back(expr->id2);
            }
            require_expr(context, scope, inner, expr->operands[1].get(), where,
                         "a findIndex predicate");
        }
        break;
    }
    case ExprKind::ListSort: {
        // Issue #1625: `list.sort(...)`. `op` is the mode: `default` takes only the list, `key`
        // binds one name for the key expression, and `less` binds two for the predicate. Like a
        // filter's item, the bindings are expression scopes: the list is validated with the outer
        // locals and the value with the inner ones.
        const bool is_default = expr->op == "default";
        const bool is_key = expr->op == "key";
        const bool is_less = expr->op == "less";
        if (!is_default && !is_key && !is_less) {
            context.report("TESSERA_IR_MALFORMED", "a list sort mode is `default`, `key` or `less`",
                           where);
        }
        if (expr->operands.size() != (is_default ? 1U : 2U)) {
            context.report("TESSERA_IR_MALFORMED",
                           is_default ? "a default list sort needs 1 operand"
                                      : "a list sort with a comparator needs 2 operands",
                           where);
        }
        if (!is_default && expr->id.empty()) {
            context.report("TESSERA_IR_MALFORMED", "a list sort comparator needs an item name",
                           where);
        }
        if (is_less) {
            if (expr->id2.empty()) {
                context.report("TESSERA_IR_MALFORMED",
                               "a list sort comparator needs a second item name", where);
            } else if (expr->id2 == expr->id) {
                context.report("TESSERA_IR_MALFORMED",
                               "the two list sort comparator items are distinct names", where);
            }
        } else if (!expr->id2.empty()) {
            context.report("TESSERA_IR_MALFORMED", "only a `less` list sort binds a second item",
                           where);
        }
        if (!expr->operands.empty() && expr->operands[0]) {
            require_expr(context, scope, locals, expr->operands[0].get(), where, "an operand");
        }
        if (expr->operands.size() == 2 && !expr->id.empty() && expr->operands[1]) {
            LocalNames inner = locals;
            inner.push_back(expr->id);
            if (is_less && !expr->id2.empty()) {
                inner.push_back(expr->id2);
            }
            require_expr(context, scope, inner, expr->operands[1].get(), where,
                         is_key ? "a sort key" : "a sort comparator");
        }
        break;
    }
    default:
        break;
    }
}

} // namespace tessera::compiler::ir
