// SPDX-License-Identifier: MIT

// The type fields slice 6 has to fill: `state[].type` and `animatedValues[].type` of
// docs/specs/ir-v1.md section 2, and the written parameter and return types of a native handler
// (section 6). Types are copied from the source syntax; the type table, alias resolution and
// expression typing are slice 4 and are not implemented here.

#include "expression_lowering_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "tessera/compiler/ir/handler_type.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

bool is_null_name(const jsx::TypeNode& type) {
    return type.kind == jsx::TypeKind::Name && type.children.empty() && type.text == "null";
}

} // namespace

// ADR-140 section 2 (#1796): a heterogeneous tuple `[T1, T2, ...]` -> `tuple<T1,T2,...>`.
std::optional<std::string> lower_tuple_type(const jsx::TypeNode& type) {
    if (type.children.empty()) {
        return std::nullopt;
    }
    std::string out = "tuple<";
    for (std::size_t i = 0; i < type.children.size(); ++i) {
        if (!type.children[i]) {
            return std::nullopt;
        }
        const std::optional<std::string> element = lower_written_type(*type.children[i]);
        if (!element) {
            return std::nullopt;
        }
        if (i > 0) {
            out += ',';
        }
        out += *element;
    }
    out += '>';
    return out;
}

std::optional<std::string> lower_written_type(const jsx::TypeNode& type) {
    switch (type.kind) {
    case jsx::TypeKind::Name:
        // ADR-111 item 4: `Record<string, T>` / `Map<string, T>` is `map<string,T>`. Issue
        // #1884 accepts a string-literal union key too; the parser expansion normalizes it to
        // `string`, so the key still lowers to the string type.
        if ((type.text == "Record" || type.text == "Map" || type.text == "ReadonlyMap") &&
            type.children.size() == 2 && type.children[0] && type.children[1]) {
            const std::optional<std::string> key = lower_written_type(*type.children[0]);
            const std::optional<std::string> value = lower_written_type(*type.children[1]);
            return key && *key == "string" && value && value->rfind("map<", 0) != 0
                       ? std::optional<std::string>("map<string," + *value + ">")
                       : std::nullopt;
        }
        if (!type.children.empty() || type.text.empty()) {
            // Generic types have no IR spelling in V1 except the array wrapper below.
            return std::nullopt;
        }
        if (type.text == "string" || ir::is_numeric_type(type.text)) {
            return type.text;
        }
        if (type.text == "boolean" || type.text == "bool") {
            return std::string("bool");
        }
        if (type.text == "number" || type.text == "null") {
            // `number` is `TESSERA_JSX_TYPE_NUMBER` in the type pass; a bare `null` has no IR type.
            return std::nullopt;
        }
        // A record or alias name. The IR validator accepts any identifier as a record type name
        // until the type table exists, so copying it is the least committal choice.
        return type.text;
    case jsx::TypeKind::StringLiteral:
        return std::string("string");
    case jsx::TypeKind::Array: {
        if (type.children.size() != 1 || !type.children[0]) {
            return std::nullopt;
        }
        const std::optional<std::string> element = lower_written_type(*type.children[0]);
        return element ? std::optional<std::string>("list<" + *element + ">") : std::nullopt;
    }
    case jsx::TypeKind::Union: {
        // `T | null` lowers to optional<T>; a union of string literals is the enum type, which the
        // IR carries as string until enums get a form of their own.
        bool all_string_literals = !type.children.empty();
        for (const jsx::TypePtr& child : type.children) {
            all_string_literals =
                all_string_literals && child && child->kind == jsx::TypeKind::StringLiteral;
        }
        if (all_string_literals) {
            return std::string("string");
        }
        if (type.children.size() == 2 && type.children[0] && type.children[1]) {
            const jsx::TypeNode& first = *type.children[0];
            const jsx::TypeNode& second = *type.children[1];
            const jsx::TypeNode* inner = nullptr;
            if (is_null_name(second)) {
                inner = &first;
            } else if (is_null_name(first)) {
                inner = &second;
            }
            if (inner != nullptr) {
                const std::optional<std::string> value = lower_written_type(*inner);
                return value ? std::optional<std::string>("optional<" + *value + ">")
                             : std::nullopt;
            }
        }
        return std::nullopt;
    }
    case jsx::TypeKind::Tuple:
        return lower_tuple_type(type);
    case jsx::TypeKind::Predicate:
        // A guard return type `v is T` is guard metadata, never a value type.
        return std::nullopt;
    case jsx::TypeKind::Function:
        // A function type is a handler value only in a context record member (issue #1612); every
        // other position keeps the callback forms of prop_records.cpp or stays unsupported.
        return std::nullopt;
    case jsx::TypeKind::Object:
    case jsx::TypeKind::Intersection:
        // An inline structural type needs a declared record name from the type table (slice 4).
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<std::string> lower_return_type(const jsx::TypePtr& type) {
    if (!type) {
        return std::string();
    }
    if (type->kind == jsx::TypeKind::Name && type->children.empty() && type->text == "void") {
        return std::string();
    }
    return lower_written_type(*type);
}

// ADR-051 section 1: a record member is a value. `lower_written_type` already lowers every value
// form of jsx-subset-v1.md section 5; what it cannot express for a record is the `children` slot
// and a function type, which the record table rejects at the member's own span.
std::optional<std::string> lower_written_value_type(const jsx::TypeNode& type) {
    if (type.kind != jsx::TypeKind::Function) {
        return lower_written_type(type);
    }
    // Issue #1612: a record member written as a function type carries a handler value:
    // `() => void` is `handler`, `(href: string) => void` is `handler<string>`.
    if (type.children.empty() || type.param_names.size() + 1 != type.children.size()) {
        return std::nullopt;
    }
    const jsx::TypeNode& result = *type.children.back();
    if (result.kind != jsx::TypeKind::Name || !result.children.empty() || result.text != "void") {
        return std::nullopt;
    }
    std::vector<std::string> params;
    for (std::size_t i = 0; i + 1 < type.children.size(); ++i) {
        if (!type.children[i]) {
            return std::nullopt;
        }
        const std::optional<std::string> param = lower_written_type(*type.children[i]);
        if (!param || !ir::is_handler_param_type(*param)) {
            return std::nullopt;
        }
        params.push_back(*param);
    }
    return ir::make_handler_type(params);
}

std::optional<std::string> constant_type(const HookLoweringContext& context,
                                         const jsx::Expr& expr) {
    if (expr.kind == jsx::ExprKind::Identifier) {
        for (const jsx::ModuleItem* item : context.analysis.constants) {
            if (item->name == expr.text) {
                return initial_literal_type(*item->constant);
            }
        }
    }
    return std::nullopt;
}

std::optional<std::string> initial_literal_type(const jsx::Expr& expr) {
    switch (expr.kind) {
    case jsx::ExprKind::Number:
        return std::string(has_fraction_or_exponent(expr.text) ? "double" : "int");
    case jsx::ExprKind::Unary:
        // `useState(-1)` is an `int` as in C++: the sign is part of the literal (#1887).
        if ((expr.text == "-" || expr.text == "+") && expr.operands.size() == 1 &&
            expr.operands[0] && expr.operands[0]->kind == jsx::ExprKind::Number) {
            return initial_literal_type(*expr.operands[0]);
        }
        return std::nullopt;
    case jsx::ExprKind::String:
        return std::string("string");
    case jsx::ExprKind::Boolean:
        return std::string("bool");
    case jsx::ExprKind::Null:
    default:
        // `null` alone has no IR type, and any other expression needs expression typing (slice 4).
        return std::nullopt;
    }
}

} // namespace tessera::compiler::lowering::internal
