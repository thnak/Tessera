// SPDX-License-Identifier: MIT

#include "emit_prop_values.hpp"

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
    if (type == "bool") {
        return std::holds_alternative<bool>(literal);
    }
    if (type == "int") {
        return std::holds_alternative<std::int64_t>(literal);
    }
    if (type == "float" || type == "length") {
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

bool prop_value_matches(std::string_view type, const ir::Expr& expr,
                        std::span<const ir::RecordType> records) {
    // ADR-051: a record-typed prop takes a record value of exactly that record (the IR validator
    // has already checked the field set and the member types).
    for (const ir::RecordType& record : records) {
        if (record.name == type) {
            return expr.kind == ir::ExprKind::Record && expr.type == record.name;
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
    for (const ir::ExprPtr& item : expr.operands) {
        if (item && !literal_matches(element, *item)) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
