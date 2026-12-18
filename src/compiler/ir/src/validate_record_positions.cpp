// SPDX-License-Identifier: MIT

// Record positions and prop arguments (docs/specs/ir-v1.md sections 4.3 and 9; ADR-051,
// ADR-103, ADR-134): where a record value (or its spread `recordUpdate` form) is allowed,
// the record-typed prop arguments of a Component node, and the list-of-record element
// forms. Split from validate_record_value.cpp at the source-size limit.

#include "validate_record_detail.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace tessera::compiler::ir {

using record_detail::find_declared_type;
using record_detail::innermost_type;
using record_detail::unwrap;

void validate_record_update_expr(ValidationContext& context, const ComponentScope& scope,
                                 const LocalNames& locals, const Expr& expr,
                                 const std::string* expected, const SourceSpan& where) {
    // ADR-066 item 3: `{ ...record, field: value }`. The base is a ref id, so it must resolve; the
    // fields are checked against the record type like a record value's.
    if (expr.type.empty() || expr.id.empty()) {
        context.report("TESSERA_IR_MALFORMED", "a record update needs a type and a base reference",
                       where);
        return;
    }
    if (!reference_resolves(scope, locals, expr.id)) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "record update base `" + expr.id + "` does not resolve", where);
    }
    validate_record_expr(context, scope, locals, expr, expected, where);
}

namespace {

void validate_record_form(ValidationContext& context, const ComponentScope& scope,
                          const LocalNames& locals, const Expr& expr, const std::string& expected,
                          const SourceSpan& where) {
    if (expr.kind == ExprKind::RecordUpdate) {
        validate_record_update_expr(context, scope, locals, expr, &expected, where);
    } else {
        validate_record_expr(context, scope, locals, expr, &expected, where);
    }
}

} // namespace

void validate_record_position(ValidationContext& context, const ComponentScope& scope,
                              const Expr* expr, const std::string& declared_type,
                              const SourceSpan& where) {
    if (expr == nullptr) {
        return;
    }
    // A `list<Record>`/`optional<Record>` position takes an ordinary expression (an array, a list
    // ref, a null); only a bare record-typed position requires a record value (issue #834).
    const bool wrapper = innermost_type(declared_type) != std::string_view(declared_type);
    // Issue #1610: an array of object literals (or spread updates) for a `list<Record>` holds
    // element record values.
    const std::optional<std::string_view> element = unwrap(declared_type, "list<");
    if (element && expr->kind == ExprKind::Array && find_declared_type(context, *element)) {
        const std::string element_type(*element);
        for (const ExprPtr& item : expr->operands) {
            if (item && (item->kind == ExprKind::Record || item->kind == ExprKind::RecordUpdate)) {
                validate_record_form(context, scope, {}, *item, element_type, where);
            } else {
                validate_expr(context, scope, {}, item.get(), where);
            }
        }
        return;
    }
    if (wrapper) {
        // Issue #1618: a `list<Record>` initial may be a mapped list or a list concat of record
        // values, so the record allowance reaches the list expression's record parts.
        const bool record_wrapped =
            find_declared_type(context, innermost_type(declared_type)) != nullptr;
        validate_expr(context, scope, {}, expr, where, record_wrapped);
        return;
    }
    // Only a project record has a value form (`record` or spread `recordUpdate`): a framework
    // payload's values come from the runtime, so a payload position takes any ordinary expression.
    if (find_declared_type(context, innermost_type(declared_type)) != nullptr) {
        if (expr->kind != ExprKind::Record && expr->kind != ExprKind::RecordUpdate) {
            context.report("TESSERA_IR_RECORD_VALUE",
                           "an initial value of record type `" + declared_type +
                               "` must be a record value",
                           where);
            return;
        }
        validate_record_form(context, scope, {}, *expr, declared_type, where);
        return;
    }
    // Not a record position: a record value here is not one of the three places section 4.3 allows.
    validate_expr(context, scope, {}, expr, where);
}

bool validate_record_prop_value(ValidationContext& context, const ComponentScope& scope,
                                const LocalNames& locals, const Expr& expr,
                                const std::string& declared_type, const SourceSpan& where) {
    const std::string_view inner = innermost_type(declared_type);
    if (find_declared_type(context, inner) == nullptr) {
        return false;
    }
    const std::string inner_type(inner);
    if (unwrap(declared_type, "list<").has_value()) {
        if (expr.kind != ExprKind::Array) {
            validate_expr(context, scope, locals, &expr, where, true);
            return true;
        }
        for (const ExprPtr& item : expr.operands) {
            if (item && (item->kind == ExprKind::Record || item->kind == ExprKind::RecordUpdate)) {
                validate_record_form(context, scope, locals, *item, inner_type, where);
            } else {
                context.report("TESSERA_IR_RECORD_VALUE",
                               "every element of a `" + declared_type + "` prop is a `" +
                                   inner_type + "` record value",
                               where);
            }
        }
        return true;
    }
    if (expr.kind == ExprKind::Record || expr.kind == ExprKind::RecordUpdate) {
        validate_record_form(context, scope, locals, expr, declared_type, where);
        return true;
    }
    validate_expr(context, scope, locals, &expr, where);
    return true;
}

bool validate_component_record_prop(ValidationContext& context, const ComponentScope& scope,
                                    const LocalNames& locals, const Node& node,
                                    const std::string& name, const Expr& value) {
    const auto target = context.components.find(node.component);
    if (target == context.components.end()) {
        return false;
    }
    for (const auto& prop : target->second->props) {
        if (prop.name == name) {
            return validate_record_prop_value(context, scope, locals, value, prop.type,
                                              node.source);
        }
    }
    return false;
}

} // namespace tessera::compiler::ir
