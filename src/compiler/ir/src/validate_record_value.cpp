// SPDX-License-Identifier: MIT

// Record value checks (docs/specs/ir-v1.md sections 4.3 and 9; ADR-051): the `record` expression,
// its field set and field values, the three positions a record value is allowed in, and a dotted
// `ref` into a declared record. The type table rules are in validate_record.cpp.

#include "validate_record_detail.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::ir {
namespace {

using record_detail::find_declared_type;
using record_detail::find_member;
using record_detail::innermost_type;
using record_detail::is_primitive_type;
using record_detail::is_record_name;
using record_detail::unwrap;

bool starts_with_local(std::string_view text, std::string_view prefix) {
    return text.rfind(prefix, 0) == 0;
}

// True when the literal `value` satisfies the scalar `type` (section 4.1 conversions apply: an
// `int` literal converts to `float` exactly, never the reverse).
bool scalar_literal_matches(const Expr& value, std::string_view type) {
    if (value.kind != ExprKind::Literal) {
        return false;
    }
    if (type == "bool") {
        return std::holds_alternative<bool>(value.literal);
    }
    if (type == "int") {
        return std::holds_alternative<std::int64_t>(value.literal);
    }
    // The other ISO numeric types (#1887): an integer type takes an integer literal that fits it
    // (a literal that does not fit is an error, as C++ narrowing in a braced initializer is);
    // `double` takes any numeric literal like `float`.
    if (const std::optional<NumericType> numeric = find_numeric_type(type)) {
        if (numeric->kind == NumericKind::Floating) {
            return std::holds_alternative<double>(value.literal) ||
                   std::holds_alternative<std::int64_t>(value.literal);
        }
        const auto* integer = std::get_if<std::int64_t>(&value.literal);
        return integer != nullptr && integer_literal_fits(*numeric, *integer);
    }
    if (ir::is_floating_type(type) || type == "length") {
        return std::holds_alternative<double>(value.literal) ||
               std::holds_alternative<std::int64_t>(value.literal);
    }
    if (type == "string" || type == "color") {
        return std::holds_alternative<std::string>(value.literal);
    }
    // `node_ref`, and a keyword type no record member may use, have no literal form.
    return false;
}

// True when `value` is a value of `type` in the first slice's forms (section 4.3): a literal, a
// nested record, or an array of literals of the element type.
bool value_matches(const ValidationContext& context, const Expr& value, std::string_view type) {
    if (const std::optional<std::string_view> element = unwrap(type, "list<")) {
        if (value.kind != ExprKind::Array) {
            return false;
        }
        // A `list<T>` value is an array of element values: a nested record where `T` is a declared
        // record (the `Image sources` list, #1299), otherwise a literal of the element type.
        const bool record_element = is_record_name(context, *element);
        for (const ExprPtr& item : value.operands) {
            if (record_element) {
                if (!item ||
                    (item->kind != ExprKind::Record && item->kind != ExprKind::RecordUpdate) ||
                    item->type != *element) {
                    return false;
                }
                continue;
            }
            if (!item || item->kind != ExprKind::Literal ||
                !scalar_literal_matches(*item, *element)) {
                return false;
            }
        }
        return true;
    }
    if (const std::optional<std::string_view> inner = unwrap(type, "optional<")) {
        // A null literal empties the member; otherwise the value is the inner type.
        if (value.kind == ExprKind::Literal && std::holds_alternative<Null>(value.literal)) {
            return true;
        }
        return value_matches(context, value, *inner);
    }
    if (is_record_name(context, type)) {
        return value.kind == ExprKind::Record;
    }
    return scalar_literal_matches(value, type);
}

// Section 4.3: a field value is a literal, a nested record, an array of literals, or (ADR-066 item
// 4) a pure expression of the member type, checked against the member type below.
bool supported_field_value(const Expr& value) {
    switch (value.kind) {
    case ExprKind::Literal:
    case ExprKind::Record:
        return true;
    case ExprKind::Array:
        // An array of literals of the element type, or (ADR-103, `list<Record>` members such as
        // `Image sources`) an array of record values of that element record. Anything else is the
        // unsupported-form rule rather than a value/type mismatch.
        for (const ExprPtr& item : value.operands) {
            if (!item || (item->kind != ExprKind::Literal && item->kind != ExprKind::Record &&
                          item->kind != ExprKind::RecordUpdate)) {
                return false;
            }
        }
        return true;
    case ExprKind::Ref:
    case ExprKind::Binary:
    case ExprKind::Unary:
    case ExprKind::Conditional:
    case ExprKind::Template:
    case ExprKind::Call:
    case ExprKind::OptionalField:
    case ExprKind::Coalesce:
    case ExprKind::ListFilter:
    case ExprKind::ListSlice:
    case ExprKind::ListConcat:
    case ExprKind::ListSort:
    case ExprKind::ListIndex:
    case ExprKind::ListMap: // issue #1533: a mapped list / reduce fold is a pure field value
    case ExprKind::ListReduce:
    case ExprKind::ListFindIndex:
    case ExprKind::Message:
    case ExprKind::TypeGuard:
    case ExprKind::CheckCast:
    case ExprKind::Lambda:
    case ExprKind::Invoke:
    case ExprKind::ComponentRef:
    case ExprKind::Element:
        return true;
    case ExprKind::HandlerRef:
        // Issue #1612: a handler member's value is a compile-time handler reference.
        return true;
    case ExprKind::RecordUpdate:
        // ADR-066 item 3: the spread form is accepted in every record position, fields included.
        return true;
    }
    return false;
}

// The static type a field value's literal (or array) form has, or nullopt for a dynamic value,
// which the expression validator checks against the member type.
std::optional<std::string> literal_type(const Expr& value) {
    if (value.kind == ExprKind::Literal) {
        if (std::holds_alternative<bool>(value.literal)) {
            return std::string("bool");
        }
        if (std::holds_alternative<std::int64_t>(value.literal)) {
            return std::string("int");
        }
        if (std::holds_alternative<double>(value.literal)) {
            return std::string("float");
        }
        if (std::holds_alternative<std::string>(value.literal)) {
            return std::string("string");
        }
        return std::string("null");
    }
    return std::nullopt;
}

} // namespace

void validate_handler_ref(ValidationContext& context, const ComponentScope& scope, const Expr& expr,
                          const std::string& expected_type, const SourceSpan& where) {
    if (expr.kind != ExprKind::HandlerRef) {
        context.report("TESSERA_IR_TYPE", "a handler value must be a declared handler identifier",
                       where);
        return;
    }
    const std::optional<HandlerTypeInfo> wanted = parse_handler_type(expected_type);
    if (!wanted) {
        context.report("TESSERA_IR_MALFORMED",
                       "handler reference expects a handler type, got `" + expected_type + "`",
                       where);
        return;
    }
    std::vector<Param> params;
    bool returns_void = true;
    bool async = false;
    if (starts_with_local(expr.id, "handler::")) {
        const Handler* handler = nullptr;
        if (scope.component != nullptr) {
            for (const Handler& candidate : scope.component->handlers) {
                if (candidate.id == expr.id) {
                    handler = &candidate;
                    break;
                }
            }
        }
        if (handler == nullptr) {
            context.report("TESSERA_IR_UNRESOLVED",
                           "handler reference `" + expr.id + "` is not a handler of this component",
                           where);
            return;
        }
        params = handler->params;
        async = handler->async;
    } else if (starts_with_local(expr.id, "bind::")) {
        const auto found = context.bindings.find(expr.id);
        if (found == context.bindings.end() ||
            (scope.component != nullptr && found->second->component != scope.component->id)) {
            context.report("TESSERA_IR_UNRESOLVED",
                           "handler reference `" + expr.id + "` is not a binding of this component",
                           where);
            return;
        }
        context.used_bindings.insert(expr.id);
        params = found->second->params;
        returns_void = found->second->return_type.empty();
    } else {
        context.report("TESSERA_IR_UNRESOLVED",
                       "handler reference `" + expr.id + "` is not a handler or binding id", where);
        return;
    }
    if (async || !returns_void || params.size() != wanted->params.size()) {
        context.report(
            "TESSERA_IR_TYPE",
            "handler `" + expr.id + "` does not have the signature `" + expected_type + "`", where);
        return;
    }
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (params[i].type != wanted->params[i]) {
            context.report("TESSERA_IR_TYPE",
                           "handler `" + expr.id + "` does not have the signature `" +
                               expected_type + "`",
                           where);
            return;
        }
    }
}

void validate_record_expr(ValidationContext& context, const ComponentScope& scope,
                          const LocalNames& locals, const Expr& expr, const std::string* expected,
                          const SourceSpan& where) {
    if (expr.type.empty()) {
        context.report("TESSERA_IR_MALFORMED", "a record value needs a record type", where);
        return;
    }
    const RecordType* type = find_declared_type(context, expr.type);
    if (type == nullptr) {
        // The type table is the only source of record values: a payload record is framework data
        // with no aggregate form, and an undeclared name is section 2.2's unknown-type rule.
        if (is_predeclared_record(expr.type)) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "the framework payload record `" + expr.type +
                               "` is not a project record and has no record value",
                           where);
        } else {
            context.report("TESSERA_IR_UNKNOWN_TYPE",
                           "record value type `" + expr.type + "` is not in the type table", where);
        }
        return;
    }
    context.used_types.insert(expr.type);
    if (expected != nullptr) {
        const std::string_view wanted = innermost_type(*expected);
        if (context.types.count(std::string(wanted)) == 0 || wanted != expr.type) {
            context.report("TESSERA_IR_RECORD_VALUE",
                           "a `" + expr.type + "` record value does not match the declared type `" +
                               std::string(wanted) + "`",
                           where);
        }
    }
    // Field set: every non-optional member exactly once, in member order; an optional member may be
    // omitted (its value is empty in the generated aggregate).
    std::unordered_set<std::string> seen;
    std::size_t last_index = 0;
    bool first = true;
    for (const RecordField& field : expr.fields) {
        std::size_t index = 0;
        const RecordMember* member = find_member(*type, field.name, index);
        if (member == nullptr) {
            context.report("TESSERA_IR_RECORD_VALUE",
                           "record `" + expr.type + "` has no member `" + field.name + "`", where);
            continue;
        }
        if (!seen.insert(field.name).second) {
            context.report("TESSERA_IR_RECORD_VALUE",
                           "duplicate field `" + field.name + "` of record `" + expr.type + "`",
                           where);
            continue;
        }
        if (!first && index <= last_index) {
            context.report("TESSERA_IR_ORDER",
                           "the fields of record `" + expr.type + "` follow member order", where);
        }
        first = false;
        last_index = index;
        if (!field.value) {
            context.report("TESSERA_IR_MALFORMED",
                           "field `" + field.name + "` of record `" + expr.type + "` has no value",
                           where);
            continue;
        }
        if (is_handler_type(member->type)) {
            const bool null_value = field.value->kind == ExprKind::Literal &&
                                    std::holds_alternative<Null>(field.value->literal);
            if (!null_value) {
                validate_handler_ref(context, scope, *field.value, member->type, where);
            }
            continue;
        }
        if (!supported_field_value(*field.value)) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "field `" + field.name + "` of record `" + expr.type +
                               "` is a record update; a field value is a literal, a record, an "
                               "array of literals or a pure expression",
                           where);
            continue;
        }
        // Section 4.3 names three field forms: a literal, a nested record, and an array of literals
        // *of the element type*. An array where the member is not a list is therefore not one of
        // the permitted forms at all, which is the unsupported-form rule, not a value/type
        // mismatch.
        if (field.value->kind == ExprKind::Array && !unwrap(member->type, "list<").has_value()) {
            context.report("TESSERA_IR_UNSUPPORTED",
                           "field `" + field.name + "` of record `" + expr.type + "` is `" +
                               member->type + "`, so an array is not one of its permitted forms",
                           where);
            continue;
        }
        if (field.value->kind == ExprKind::Record) {
            validate_record_expr(context, scope, locals, *field.value, &member->type, where);
            continue;
        }
        if (field.value->kind == ExprKind::RecordUpdate) {
            validate_record_update_expr(context, scope, locals, *field.value, &member->type, where);
            continue;
        }
        if (field.value->kind == ExprKind::Array) {
            // An array of literals of the element type, or of record values of the element
            // record (ADR-103). The element check keeps a `list<Slide>` from holding a `Size`.
            if (!value_matches(context, *field.value, member->type)) {
                context.report("TESSERA_IR_RECORD_VALUE",
                               "field `" + field.name + "` of record `" + expr.type +
                                   "` must be `" + member->type + "`",
                               where);
                continue;
            }
            validate_expr(context, scope, locals, field.value.get(), where, true);
            continue;
        }
        if (!literal_type(*field.value).has_value()) {
            // ADR-066 item 4: a pure expression of the member type. Its references resolve against
            // the component scope and the handler's locals, which is what lets a reducer case read
            // the cell it writes; the expression rules type it as usual.
            validate_expr(context, scope, locals, field.value.get(), where);
            continue;
        }
        if (!value_matches(context, *field.value, member->type)) {
            context.report("TESSERA_IR_RECORD_VALUE",
                           "field `" + field.name + "` of record `" + expr.type + "` must be `" +
                               member->type + "`",
                           where);
            continue;
        }
        // A literal field value is still checked for e.g. a non-finite float (section 9).
        validate_expr(context, scope, locals, field.value.get(), where, true);
    }
    for (const RecordMember& member : type->members) {
        // ADR-066 item 3: a `recordUpdate` starts from a complete base, so it only has to name
        // members that exist; the ones it omits keep the base's value. A plain `record` value has
        // no base, so every required member must be written.
        if (expr.kind == ExprKind::RecordUpdate) {
            continue;
        }
        if (!member.optional && !is_handler_type(member.type) && seen.count(member.name) == 0) {
            context.report("TESSERA_IR_RECORD_VALUE",
                           "record `" + expr.type + "` is missing the required member `" +
                               member.name + "`",
                           where);
        }
    }
}

} // namespace tessera::compiler::ir
