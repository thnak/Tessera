// SPDX-License-Identifier: MIT

// ADR-140 section 2 (#1796): the dynamic value operations of the evaluator.
//   * `TypeGuard`: a user type guard call evaluates its predicate with the parameter bound.
//   * `CheckCast`: a checked cast to a declared type converts the input (a typed value or a JSON
//     tree) and returns a `CastFailure` value when it does not fit. A failure is a value, never an
//     exception or undefined behavior.

#include "operators.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::eval {
namespace {

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

std::optional<std::string_view> unwrap_type(std::string_view type, std::string_view wrapper) {
    type = trimmed(type);
    if (type.size() <= wrapper.size() + 1 || !type.starts_with(wrapper) || type.back() != '>') {
        return std::nullopt;
    }
    return trimmed(type.substr(wrapper.size(), type.size() - wrapper.size() - 1));
}

// Splits `T1,T2,...` at top-level commas; nullopt for an empty or malformed list.
std::optional<std::vector<std::string_view>> split_tuple(std::string_view body) {
    std::vector<std::string_view> out;
    int depth = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i < body.size(); ++i) {
        const char c = body[i];
        if (c == '<') {
            ++depth;
        } else if (c == '>') {
            if (depth == 0) {
                return std::nullopt;
            }
            --depth;
        } else if (c == ',' && depth == 0) {
            if (i == start) {
                return std::nullopt;
            }
            out.push_back(trimmed(body.substr(start, i - start)));
            start = i + 1;
        }
    }
    if (depth != 0 || start >= body.size()) {
        return std::nullopt;
    }
    out.push_back(trimmed(body.substr(start)));
    return out;
}

Value failure(std::string_view expected, std::string reason) {
    return Value::of_cast_failure(CastFailure{std::string(expected), std::move(reason)});
}

std::string reason_of(const Value& value) {
    if (const CastFailure* failed = value.as_cast_failure()) {
        return failed->reason;
    }
    return "value does not fit";
}

const ir::RecordType* find_record(const std::vector<ir::RecordType>* types, std::string_view name) {
    if (types == nullptr) {
        return nullptr;
    }
    for (const ir::RecordType& record : *types) {
        if (record.name == name) {
            return &record;
        }
    }
    return nullptr;
}

} // namespace

std::expected<Value, EvalError> Evaluator::eval_type_guard(const ir::Expr& expr, const Scope& scope,
                                                           std::size_t depth) {
    if (expr.id.empty() || expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
        return std::unexpected(
            EvalError{"TESSERA_IR_EVAL_MALFORMED",
                      "a type guard needs a parameter, a value and a predicate"});
    }
    auto value = eval(*expr.operands[0], scope, depth + 1);
    if (!value) {
        return value;
    }
    Scope inner = copy_scope(scope);
    inner[expr.id] = *value;
    auto held = eval(*expr.operands[1], inner, depth + 1);
    if (!held) {
        return held;
    }
    const bool* flag = held->as_bool();
    if (flag == nullptr) {
        return std::unexpected(
            EvalError{"TESSERA_IR_EVAL_TYPE", "a type guard predicate must be a bool, got " +
                                                  std::string(type_name(*held))});
    }
    return Value::of_bool(*flag);
}

std::expected<Value, EvalError> Evaluator::eval_check_cast(const ir::Expr& expr, const Scope& scope,
                                                           std::size_t depth) {
    if (expr.type.empty() || expr.operands.size() != 1 || !expr.operands[0]) {
        return std::unexpected(
            EvalError{"TESSERA_IR_EVAL_MALFORMED", "a checked cast needs a type and a value"});
    }
    auto value = eval(*expr.operands[0], scope, depth + 1);
    if (!value) {
        return value;
    }
    return cast_value(*value, expr.type);
}

Value Evaluator::cast_value(const Value& value, std::string_view type, std::size_t depth) const {
    type = trimmed(type);
    constexpr std::size_t kMaxCastDepth = 64;
    if (depth > kMaxCastDepth) {
        return failure(type, "cast type nests too deeply");
    }
    if (type.empty() || type == "unknown") {
        return value;
    }
    // A CastFailure input propagates its reason: a failed cast stays a failed cast.
    if (value.as_cast_failure() != nullptr) {
        return value;
    }
    // JSON null is absent; optional<T> and null-typed casts accept it.
    if (const JsonValue* json = value.as_json()) {
        if (json->kind == JsonValue::Kind::Null) {
            if (type == "null" || type.starts_with("optional<")) {
                return Value::null();
            }
            return failure(type, "null does not fit `" + std::string(type) + "`");
        }
    }
    if (type == "string") {
        if (value.as_string() != nullptr) {
            return value;
        }
        if (const JsonValue* json = value.as_json();
            json != nullptr && json->kind == JsonValue::Kind::String) {
            return Value::of_string(json->text);
        }
        return failure(type, "expected string");
    }
    if (type == "bool") {
        if (value.as_bool() != nullptr) {
            return value;
        }
        if (const JsonValue* json = value.as_json();
            json != nullptr && json->kind == JsonValue::Kind::Bool) {
            return Value::of_bool(json->boolean);
        }
        return failure(type, "expected bool");
    }
    if (type == "int" || type == "int8_t" || type == "int16_t" || type == "int32_t" ||
        type == "int64_t" || type == "uint8_t" || type == "uint16_t" || type == "uint32_t" ||
        type == "uint64_t") {
        if (const std::int32_t* integer = value.as_int()) {
            return Value::of_int(*integer);
        }
        std::optional<double> number;
        if (const double* real = value.as_float()) {
            number = *real;
        } else if (const JsonValue* json = value.as_json();
                   json != nullptr && json->kind == JsonValue::Kind::Number) {
            number = json->number;
        }
        if (!number || !std::isfinite(*number) || std::trunc(*number) != *number) {
            return failure(type, "expected an integer number");
        }
        if (*number < static_cast<double>(std::numeric_limits<std::int32_t>::min()) ||
            *number > static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
            return failure(type, "integer is outside the int range");
        }
        return Value::of_int(static_cast<std::int32_t>(*number));
    }
    if (type == "float" || type == "double") {
        if (value.is_number()) {
            return Value::of_float(value.number());
        }
        if (const JsonValue* json = value.as_json();
            json != nullptr && json->kind == JsonValue::Kind::Number) {
            return Value::of_float(json->number);
        }
        return failure(type, "expected a number");
    }
    if (type == "null") {
        return value.is_null() ? Value::null() : failure(type, "expected null");
    }
    if (const std::optional<std::string_view> inner = unwrap_type(type, "optional<")) {
        if (value.is_null()) {
            return Value::null();
        }
        Value cast = cast_value(value, *inner, depth + 1);
        if (cast.as_cast_failure() != nullptr) {
            return failure(type, "optional: " + reason_of(cast));
        }
        return cast;
    }
    if (const std::optional<std::string_view> element = unwrap_type(type, "list<")) {
        List out;
        if (const List* list = value.as_list()) {
            out.reserve(list->size());
            for (std::size_t i = 0; i < list->size(); ++i) {
                Value cast = cast_value((*list)[i], *element, depth + 1);
                if (cast.as_cast_failure() != nullptr) {
                    return failure(type, "element " + std::to_string(i) + ": " + reason_of(cast));
                }
                out.push_back(std::move(cast));
            }
            return Value::of_list(std::move(out));
        }
        if (const TupleValue* tuple = value.as_tuple()) {
            out.reserve(tuple->elements.size());
            for (std::size_t i = 0; i < tuple->elements.size(); ++i) {
                Value cast = cast_value(tuple->elements[i], *element, depth + 1);
                if (cast.as_cast_failure() != nullptr) {
                    return failure(type, "element " + std::to_string(i) + ": " + reason_of(cast));
                }
                out.push_back(std::move(cast));
            }
            return Value::of_list(std::move(out));
        }
        if (const JsonValue* json = value.as_json();
            json != nullptr && json->kind == JsonValue::Kind::Array) {
            out.reserve(json->items.size());
            for (std::size_t i = 0; i < json->items.size(); ++i) {
                Value cast = cast_value(json->items[i], *element, depth + 1);
                if (cast.as_cast_failure() != nullptr) {
                    return failure(type, "element " + std::to_string(i) + ": " + reason_of(cast));
                }
                out.push_back(std::move(cast));
            }
            return Value::of_list(std::move(out));
        }
        return failure(type, "expected a list or JSON array");
    }
    if (const std::optional<std::string_view> tuple_body = unwrap_type(type, "tuple<")) {
        const std::optional<std::vector<std::string_view>> elements = split_tuple(*tuple_body);
        if (!elements) {
            return failure(type, "malformed tuple type");
        }
        const auto convert = [&](const std::vector<Value>& items) -> Value {
            if (items.size() != elements->size()) {
                return failure(type, "tuple has " + std::to_string(items.size()) + " element(s), " +
                                         "expected " + std::to_string(elements->size()));
            }
            TupleValue out;
            out.elements.reserve(items.size());
            for (std::size_t i = 0; i < items.size(); ++i) {
                Value cast = cast_value(items[i], (*elements)[i], depth + 1);
                if (cast.as_cast_failure() != nullptr) {
                    return failure(type, "element " + std::to_string(i) + ": " + reason_of(cast));
                }
                out.elements.push_back(std::move(cast));
            }
            return Value::of_tuple(std::move(out));
        };
        if (const TupleValue* tuple = value.as_tuple()) {
            return convert(tuple->elements);
        }
        if (const List* list = value.as_list()) {
            return convert(*list);
        }
        if (const JsonValue* json = value.as_json();
            json != nullptr && json->kind == JsonValue::Kind::Array) {
            return convert(json->items);
        }
        return failure(type, "expected a tuple or array");
    }
    if (const std::optional<std::string_view> value_type = unwrap_type(type, "map<string,")) {
        MapValue out;
        const auto cast_entry = [&](const std::string& key, const Value& item) -> bool {
            Value cast = cast_value(item, *value_type, depth + 1);
            if (cast.as_cast_failure() != nullptr) {
                return false;
            }
            out.entries.emplace_back(key, std::move(cast));
            return true;
        };
        if (const MapValue* map = value.as_map()) {
            for (const auto& entry : map->entries) {
                if (!cast_entry(entry.first, entry.second)) {
                    return failure(type, "member `" + entry.first + "` does not fit");
                }
            }
            if (map->zero) {
                Value zero = cast_value(*map->zero, *value_type, depth + 1);
                if (zero.as_cast_failure() != nullptr) {
                    return failure(type, "map zero: " + reason_of(zero));
                }
                out.zero = std::move(zero);
            }
            return Value::of_map(std::move(out));
        }
        if (const JsonValue* json = value.as_json();
            json != nullptr && json->kind == JsonValue::Kind::Object) {
            for (const auto& member : json->members) {
                if (!cast_entry(member.first, member.second)) {
                    return failure(type, "object member `" + member.first + "` does not fit");
                }
            }
            return Value::of_map(std::move(out));
        }
        return failure(type, "expected a map or JSON object");
    }
    if (const ir::RecordType* record = find_record(record_types_, type)) {
        const auto convert_member = [&](const ir::RecordMember& member, const Value& raw) -> Value {
            return cast_value(raw, member.type, depth + 1);
        };
        if (const JsonValue* json = value.as_json();
            json != nullptr && json->kind == JsonValue::Kind::Object) {
            Record out;
            out.type = record->name;
            for (const ir::RecordMember& member : record->members) {
                const Value* raw = json->find(member.name);
                if (raw == nullptr) {
                    if (member.optional) {
                        continue;
                    }
                    return failure(type, "missing member `" + member.name + "`");
                }
                Value cast = convert_member(member, *raw);
                if (cast.as_cast_failure() != nullptr) {
                    return failure(type, "member `" + member.name + "`: " + reason_of(cast));
                }
                out.fields.push_back(RecordField{member.name, std::move(cast)});
            }
            return Value::of_record(std::move(out));
        }
        if (const Record* current = value.as_record()) {
            if (current->type != record->name) {
                return failure(type, "expected record `" + std::string(record->name) + "`, got `" +
                                         current->type + "`");
            }
            Record out;
            out.type = current->type;
            for (const RecordField& field : current->fields) {
                const Value* raw = &field.value;
                const auto declared = std::find_if(
                    record->members.begin(), record->members.end(),
                    [&](const ir::RecordMember& member) { return member.name == field.name; });
                if (declared == record->members.end()) {
                    return failure(type, "unknown member `" + field.name + "`");
                }
                Value cast = convert_member(*declared, *raw);
                if (cast.as_cast_failure() != nullptr) {
                    return failure(type, "member `" + field.name + "`: " + reason_of(cast));
                }
                out.fields.push_back(RecordField{field.name, std::move(cast)});
            }
            for (const ir::RecordMember& member : record->members) {
                const bool present = std::any_of(
                    out.fields.begin(), out.fields.end(),
                    [&](const RecordField& field) { return field.name == member.name; });
                if (!present && !member.optional) {
                    return failure(type, "missing member `" + member.name + "`");
                }
            }
            return Value::of_record(std::move(out));
        }
        return failure(type,
                       "expected a JSON object or record `" + std::string(record->name) + "`");
    }
    return failure(type, "unknown or unsupported cast target");
}

} // namespace tessera::compiler::eval
