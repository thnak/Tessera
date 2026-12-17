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
using record_detail::innermost_type;
using record_detail::is_primitive_type;
using record_detail::is_record_name;
using record_detail::unwrap;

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
                if (!item || item->kind != ExprKind::Record || item->type != *element) {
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
            if (!item || (item->kind != ExprKind::Literal && item->kind != ExprKind::Record)) {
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
    case ExprKind::Message:
        return true;
    case ExprKind::RecordUpdate:
        // A record update is a whole-record value, never one field's value.
        return false;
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

const RecordMember* find_member(const RecordType& type, std::string_view name, std::size_t& index) {
    for (std::size_t i = 0; i < type.members.size(); ++i) {
        if (type.members[i].name == name) {
            index = i;
            return &type.members[i];
        }
    }
    return nullptr;
}

} // namespace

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
        if (!member.optional && seen.count(member.name) == 0) {
            context.report("TESSERA_IR_RECORD_VALUE",
                           "record `" + expr.type + "` is missing the required member `" +
                               member.name + "`",
                           where);
        }
    }
}

void validate_record_position(ValidationContext& context, const ComponentScope& scope,
                              const Expr* expr, const std::string& declared_type,
                              const SourceSpan& where) {
    if (expr == nullptr) {
        return;
    }
    // A `list<Record>`/`optional<Record>` position takes an ordinary expression (an array, a list
    // ref, a null); only a bare record-typed position requires a record value (issue #834).
    const bool wrapper = innermost_type(declared_type) != std::string_view(declared_type);
    // Issue #1610: an array of object literals for a `list<Record>` holds element record values.
    const std::optional<std::string_view> element = unwrap(declared_type, "list<");
    if (element && expr->kind == ExprKind::Array && find_declared_type(context, *element)) {
        const std::string element_type(*element);
        for (const ExprPtr& item : expr->operands) {
            if (item && item->kind == ExprKind::Record) {
                validate_record_expr(context, scope, {}, *item, &element_type, where);
            } else {
                validate_expr(context, scope, {}, item.get(), where);
            }
        }
        return;
    }
    if (wrapper) {
        validate_expr(context, scope, {}, expr, where);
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
        validate_record_expr(context, scope, {}, *expr, &declared_type, where);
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
            validate_expr(context, scope, locals, &expr, where);
            return true;
        }
        for (const ExprPtr& item : expr.operands) {
            if (item && item->kind == ExprKind::Record) {
                validate_record_expr(context, scope, locals, *item, &inner_type, where);
            } else {
                context.report("TESSERA_IR_RECORD_VALUE",
                               "every element of a `" + declared_type + "` prop is a `" +
                                   inner_type + "` record value",
                               where);
            }
        }
        return true;
    }
    if (expr.kind == ExprKind::Record) {
        validate_record_expr(context, scope, locals, expr, &declared_type, where);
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

namespace {

// Walks the dotted path `rest` through the declared records, starting at `start_type`.
void walk_record_path(ValidationContext& context, std::string_view id, std::string_view start_type,
                      std::string_view rest, const SourceSpan& where) {
    // Walk each dotted segment through the declared records; a payload record's members are element
    // schema data, so the walk stops there (section 9.1, "deliberately not covered").
    std::string current(start_type);
    while (true) {
        const std::string_view inner = innermost_type(current);
        if (inner != current) {
            if (unwrap(current, "list<").has_value()) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "`" + std::string(id) + "` indexes a list member", where);
                return;
            }
            current = std::string(inner);
        }
        const RecordType* type = find_declared_type(context, current);
        if (type == nullptr) {
            return; // A payload record or a non-record base: not member-checked in this slice.
        }
        const std::size_t next = rest.find('.');
        const std::string_view segment = rest.substr(0, next);
        std::size_t index = 0;
        const RecordMember* member = find_member(*type, segment, index);
        if (member == nullptr) {
            context.report("TESSERA_IR_UNRESOLVED",
                           "`" + std::string(id) + "` reads `" + std::string(segment) +
                               "`, which record `" + current + "` does not have",
                           where);
            return;
        }
        context.used_types.insert(current);
        if (next == std::string_view::npos) {
            return;
        }
        current = member->type;
        rest = rest.substr(next + 1);
    }
}

} // namespace

void validate_reference_member(ValidationContext& context, const ComponentScope& scope,
                               std::string_view id, const SourceSpan& where) {
    const std::size_t dot = id.find('.');
    // ADR-067 item 1: a resource is read through exactly one of three members; the bare id is a
    // record, not a value.
    if (id.substr(0, 5) == "res::") {
        const std::string_view member = dot == std::string_view::npos ? "" : id.substr(dot + 1);
        // `res::feed.data.title` reads a field of a record-typed `.data` (issue #1525): the
        // remainder is walked through the declared record like a record cell.
        if (member.substr(0, 5) == "data.") {
            const auto data = scope.declared_types.find(std::string(id.substr(0, dot + 5)));
            if (data == scope.declared_types.end()) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "`" + std::string(id) +
                                   "` reads a field of the data of an untyped resource",
                               where);
                return;
            }
            walk_record_path(context, id, data->second, member.substr(5), where);
            return;
        }
        if (member != "status" && member != "data" && member != "error") {
            context.report("TESSERA_IR_UNRESOLVED",
                           "`" + std::string(id) +
                               "` must read `.status`, `.data` or `.error` of the resource",
                           where);
        }
        return;
    }
    if (dot == std::string_view::npos) {
        return;
    }
    const auto declared = scope.declared_types.find(std::string(id.substr(0, dot)));
    if (declared == scope.declared_types.end()) {
        // A loop item or a handler parameter: its element type is not a module-level record.
        return;
    }
    walk_record_path(context, id, declared->second, id.substr(dot + 1), where);
}

void validate_list_index_path(ValidationContext& context, const ComponentScope& scope,
                              const Expr& list, std::string_view path, const SourceSpan& where) {
    // Issue #1610 (ADR-134): a declared list read by index is a value list; a path names members.
    const Expr* ref = list_source_ref(list);
    if (ref == nullptr || ref->id.find('.') != std::string::npos) {
        return; // a literal, a concat, a loop local or a dotted member: not typed here
    }
    const auto declared = scope.declared_types.find(ref->id);
    if (declared == scope.declared_types.end()) {
        return;
    }
    const std::optional<std::string_view> element = unwrap(declared->second, "list<");
    if (!element || *element == "element") {
        context.report(element ? "TESSERA_IR_SLOT" : "TESSERA_IR_UNSUPPORTED",
                       "`" + ref->id + "` is `" + declared->second + "`; a list index reads " +
                           (element ? "an element list only as a child, `{list[i]}`"
                                    : "a value list (`list<T>`)"),
                       where);
        return;
    }
    if (!path.empty() && element->find('<') == std::string_view::npos &&
        find_declared_type(context, *element) == nullptr) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "`" + ref->id + "` holds `" + std::string(*element) +
                           "`, which has no member `" + std::string(path) + "`",
                       where);
    } else if (!path.empty()) {
        walk_record_path(context, ref->id + "[]." + std::string(path), *element, path, where);
    }
}

} // namespace tessera::compiler::ir
