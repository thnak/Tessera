// SPDX-License-Identifier: MIT

#include "emit_prop_values.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

// A literal prop value must fit the declared prop type. A non-literal expression is accepted: its
// type needs the type table (docs/specs/ir-v1.md section 2; slice 4).
bool literal_matches(std::string_view type, const ir::Expr& expr) {
    if (expr.kind != ir::ExprKind::Literal) {
        return true;
    }
    const ir::LiteralValue& literal = expr.literal;
    if (type == "bool" || type == "element") { // ADR-131: a named slot's value is its presence
        return std::holds_alternative<bool>(literal);
    }
    if (type == "int") {
        return std::holds_alternative<std::int64_t>(literal);
    }
    if (ir::is_floating_type(type) || type == "length") {
        return std::holds_alternative<std::int64_t>(literal) ||
               std::holds_alternative<double>(literal);
    }
    if (type == "string" || type == "color") {
        return std::holds_alternative<std::string>(literal);
    }
    return false;
}

} // namespace

std::string_view list_element(std::string_view type) {
    if (type.size() > 6 && type.rfind("list<", 0) == 0 && type.back() == '>') {
        return type.substr(5, type.size() - 6);
    }
    return {};
}

std::string_view literal_kind(const ir::LiteralValue& literal) {
    if (std::holds_alternative<ir::Null>(literal)) {
        return "null";
    }
    if (std::holds_alternative<bool>(literal)) {
        return "boolean";
    }
    if (std::holds_alternative<std::int64_t>(literal)) {
        return "integer";
    }
    if (std::holds_alternative<double>(literal)) {
        return "float";
    }
    return "string";
}

namespace {

bool is_declared_record(std::string_view type, std::span<const ir::RecordType> records) {
    return std::any_of(records.begin(), records.end(),
                       [&](const ir::RecordType& record) { return record.name == type; });
}

} // namespace

bool prop_value_matches(std::string_view type, const ir::Expr& expr,
                        std::span<const ir::RecordType> records) {
    // ADR-051: a record-typed prop takes a record value of exactly that record (the IR validator
    // has already checked the field set and the member types). ADR-103: `optional<Record>` takes
    // one too (or a reference or null), and a `list<Record>` an array of them.
    if (is_declared_record(type, records)) {
        return expr.kind == ir::ExprKind::Record ? expr.type == type
                                                 : expr.kind != ir::ExprKind::Literal;
    }
    if (type.size() > 10 && type.rfind("optional<", 0) == 0 && type.back() == '>') {
        const std::string_view inner = type.substr(9, type.size() - 10);
        if (is_declared_record(inner, records)) {
            return expr.kind == ir::ExprKind::Record ? expr.type == inner : true;
        }
    }
    const std::string_view element = list_element(type);
    if (element.empty()) {
        return literal_matches(type, expr);
    }
    // A list prop takes an array literal (checked element-wise) or an expression of unknown type.
    if (expr.kind != ir::ExprKind::Array) {
        return expr.kind != ir::ExprKind::Literal;
    }
    const bool record_element = is_declared_record(element, records);
    for (const ir::ExprPtr& item : expr.operands) {
        if (!item) {
            continue;
        }
        if (record_element ? !(item->kind == ir::ExprKind::Record && item->type == element)
                           : !literal_matches(element, *item)) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
