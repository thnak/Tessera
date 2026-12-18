// SPDX-License-Identifier: MIT

#include "tessera/compiler/eval/number_text.hpp"
#include "tessera/compiler/eval/value.hpp"

#include <bit>
#include <cmath>
#include <cstddef>
#include <utility>

namespace tessera::compiler::eval {

Value Value::null() {
    return Value{Null{}};
}
Value Value::of_bool(bool value) {
    return Value{value};
}
Value Value::of_int(std::int32_t value) {
    return Value{value};
}
Value Value::of_float(double value) {
    return Value{value};
}
Value Value::of_date(DateValue value) {
    return Value{value};
}
Value Value::of_string(std::string value) {
    return Value{std::move(value)};
}
Value Value::of_list(List value) {
    return Value{std::move(value)};
}
Value Value::of_record(Record value) {
    return Value{std::make_shared<Record>(std::move(value))};
}
Value Value::of_map(MapValue value) {
    return Value{std::make_shared<MapValue>(std::move(value))};
}
Value Value::of_json(JsonValue value) {
    return Value{std::make_shared<JsonValue>(std::move(value))};
}
Value Value::of_tuple(TupleValue value) {
    return Value{std::make_shared<TupleValue>(std::move(value))};
}
Value Value::of_cast_failure(CastFailure value) {
    return Value{std::make_shared<CastFailure>(std::move(value))};
}
Value Value::of_function(FunctionValue value) {
    return Value{std::make_shared<FunctionValue>(std::move(value))};
}
Value Value::of_element(ElementValue value) {
    return Value{std::make_shared<ElementValue>(std::move(value))};
}

double Value::number() const noexcept {
    if (const std::int32_t* integer = as_int()) {
        return static_cast<double>(*integer);
    }
    if (const double* number = as_float()) {
        return *number;
    }
    return 0.0;
}

bool identical(const Value& a, const Value& b) {
    if (a.data.index() != b.data.index()) {
        return false;
    }
    if (const double* left = a.as_float()) {
        const double right = *b.as_float();
        if (std::isnan(*left) || std::isnan(right)) {
            return std::isnan(*left) && std::isnan(right);
        }
        return std::bit_cast<std::uint64_t>(*left) == std::bit_cast<std::uint64_t>(right);
    }
    if (const DateValue* left = a.as_date()) {
        const DateValue& right = *b.as_date();
        if (std::isnan(left->epoch_ms) || std::isnan(right.epoch_ms)) {
            return std::isnan(left->epoch_ms) && std::isnan(right.epoch_ms);
        }
        return std::bit_cast<std::uint64_t>(left->epoch_ms) ==
               std::bit_cast<std::uint64_t>(right.epoch_ms);
    }
    if (const List* left = a.as_list()) {
        const List& right = *b.as_list();
        if (left->size() != right.size()) {
            return false;
        }
        for (std::size_t i = 0; i < left->size(); ++i) {
            if (!identical((*left)[i], right[i])) {
                return false;
            }
        }
        return true;
    }
    if (const Record* left = a.as_record()) {
        const Record& right = *b.as_record();
        // The declared type is part of the value: two records with the same fields but different
        // types are different values, as they are in generated C++.
        if (left->type != right.type || left->fields.size() != right.fields.size()) {
            return false;
        }
        for (std::size_t i = 0; i < left->fields.size(); ++i) {
            if (left->fields[i].name != right.fields[i].name ||
                !identical(left->fields[i].value, right.fields[i].value)) {
                return false;
            }
        }
        return true;
    }
    if (const std::int32_t* left = a.as_int()) {
        return *left == *b.as_int();
    }
    if (const bool* left = a.as_bool()) {
        return *left == *b.as_bool();
    }
    if (const std::string* left = a.as_string()) {
        return *left == *b.as_string();
    }
    if (const MapValue* left = a.as_map()) {
        const MapValue& right = *b.as_map();
        if (left->entries.size() != right.entries.size()) {
            return false;
        }
        for (std::size_t i = 0; i < left->entries.size(); ++i) {
            if (left->entries[i].first != right.entries[i].first ||
                !identical(left->entries[i].second, right.entries[i].second)) {
                return false;
            }
        }
        return true;
    }
    if (const JsonValue* left = a.as_json()) {
        const JsonValue& right = *b.as_json();
        if (left->kind != right.kind) {
            return false;
        }
        switch (left->kind) {
        case JsonValue::Kind::Null:
            return true;
        case JsonValue::Kind::Bool:
            return left->boolean == right.boolean;
        case JsonValue::Kind::Number: {
            if (std::isnan(left->number) || std::isnan(right.number)) {
                return std::isnan(left->number) && std::isnan(right.number);
            }
            return std::bit_cast<std::uint64_t>(left->number) ==
                   std::bit_cast<std::uint64_t>(right.number);
        }
        case JsonValue::Kind::String:
            return left->text == right.text;
        case JsonValue::Kind::Array:
            if (left->items.size() != right.items.size()) {
                return false;
            }
            for (std::size_t i = 0; i < left->items.size(); ++i) {
                if (!identical(left->items[i], right.items[i])) {
                    return false;
                }
            }
            return true;
        case JsonValue::Kind::Object:
            if (left->members.size() != right.members.size()) {
                return false;
            }
            for (std::size_t i = 0; i < left->members.size(); ++i) {
                if (left->members[i].first != right.members[i].first ||
                    !identical(left->members[i].second, right.members[i].second)) {
                    return false;
                }
            }
            return true;
        }
        return false;
    }
    if (const TupleValue* left = a.as_tuple()) {
        const TupleValue& right = *b.as_tuple();
        if (left->elements.size() != right.elements.size()) {
            return false;
        }
        for (std::size_t i = 0; i < left->elements.size(); ++i) {
            if (!identical(left->elements[i], right.elements[i])) {
                return false;
            }
        }
        return true;
    }
    if (const CastFailure* left = a.as_cast_failure()) {
        const CastFailure& right = *b.as_cast_failure();
        return left->expected == right.expected && left->reason == right.reason;
    }
    if (const FunctionValue* left = a.as_function()) {
        return left == b.as_function();
    }
    if (const ElementValue* left = a.as_element()) {
        return left == b.as_element();
    }
    return true; // both null
}

std::string_view type_name(const Value& value) {
    if (value.as_bool() != nullptr) {
        return "bool";
    }
    if (value.as_int() != nullptr) {
        return "int";
    }
    if (value.as_float() != nullptr) {
        return "float";
    }
    if (value.as_date() != nullptr) {
        return "date";
    }
    if (value.as_string() != nullptr) {
        return "string";
    }
    if (value.as_list() != nullptr) {
        return "list";
    }
    if (value.as_record() != nullptr) {
        return "record";
    }
    if (value.as_map() != nullptr) {
        return "map";
    }
    if (value.as_json() != nullptr) {
        return "json";
    }
    if (value.as_tuple() != nullptr) {
        return "tuple";
    }
    if (value.as_cast_failure() != nullptr) {
        return "cast-error";
    }
    if (value.as_function() != nullptr) {
        return "function";
    }
    if (value.as_element() != nullptr) {
        return "element";
    }
    return "null";
}

std::string_view typeof_name(const Value& value) {
    if (value.as_function() != nullptr) {
        return "function";
    }
    if (value.as_string() != nullptr) {
        return "string";
    }
    if (value.is_number()) {
        return "number";
    }
    if (value.as_bool() != nullptr) {
        return "boolean";
    }
    if (const JsonValue* json = value.as_json()) {
        switch (json->kind) {
        case JsonValue::Kind::String:
            return "string";
        case JsonValue::Kind::Number:
            return "number";
        case JsonValue::Kind::Bool:
            return "boolean";
        case JsonValue::Kind::Null:
        case JsonValue::Kind::Array:
        case JsonValue::Kind::Object:
            return "object";
        }
    }
    return "object";
}

bool is_array_value(const Value& value) noexcept {
    if (value.as_list() != nullptr || value.as_tuple() != nullptr) {
        return true;
    }
    const JsonValue* json = value.as_json();
    return json != nullptr && json->kind == JsonValue::Kind::Array;
}

std::string describe(const Value& value) {
    if (value.as_function() != nullptr) {
        return "<function>";
    }
    if (value.as_element() != nullptr) {
        return "<element>";
    }
    if (const bool* flag = value.as_bool()) {
        return *flag ? "true" : "false";
    }
    if (const std::int32_t* integer = value.as_int()) {
        return int_text(*integer);
    }
    if (const double* number = value.as_float()) {
        return float_text(*number);
    }
    if (const DateValue* date = value.as_date()) {
        return "Date(" + float_text(date->epoch_ms) + ")";
    }
    if (const std::string* text = value.as_string()) {
        return "\"" + *text + "\"";
    }
    if (const List* list = value.as_list()) {
        std::string out = "[";
        for (std::size_t i = 0; i < list->size(); ++i) {
            out += i == 0 ? "" : ", ";
            out += describe((*list)[i]);
        }
        return out + "]";
    }
    if (const Record* record = value.as_record()) {
        // `Size{w = 1, h = 2}`, the same shape the generated aggregate uses, so a diagnostic that
        // prints a record reads like the C++ it will become.
        std::string out = record->type + "{";
        for (std::size_t i = 0; i < record->fields.size(); ++i) {
            out += i == 0 ? "" : ", ";
            out += record->fields[i].name + " = " + describe(record->fields[i].value);
        }
        return out + "}";
    }
    if (const MapValue* map = value.as_map()) {
        std::string out = "{";
        for (std::size_t i = 0; i < map->entries.size(); ++i) {
            out += i == 0 ? "" : ", ";
            out += "\"" + map->entries[i].first + "\": " + describe(map->entries[i].second);
        }
        return out + "}";
    }
    if (const JsonValue* json = value.as_json()) {
        switch (json->kind) {
        case JsonValue::Kind::Null:
            return "null";
        case JsonValue::Kind::Bool:
            return json->boolean ? "true" : "false";
        case JsonValue::Kind::Number:
            return float_text(json->number);
        case JsonValue::Kind::String:
            return "\"" + json->text + "\"";
        case JsonValue::Kind::Array: {
            std::string out = "[";
            for (std::size_t i = 0; i < json->items.size(); ++i) {
                out += i == 0 ? "" : ", ";
                out += describe(json->items[i]);
            }
            return out + "]";
        }
        case JsonValue::Kind::Object: {
            std::string out = "{";
            for (std::size_t i = 0; i < json->members.size(); ++i) {
                out += i == 0 ? "" : ", ";
                out += "\"" + json->members[i].first + "\": " + describe(json->members[i].second);
            }
            return out + "}";
        }
        }
    }
    if (const TupleValue* tuple = value.as_tuple()) {
        std::string out = "(";
        for (std::size_t i = 0; i < tuple->elements.size(); ++i) {
            out += i == 0 ? "" : ", ";
            out += describe(tuple->elements[i]);
        }
        return out + ")";
    }
    if (const CastFailure* failure = value.as_cast_failure()) {
        return "castFailed(" + failure->expected + ": " + failure->reason + ")";
    }
    return "null";
}

} // namespace tessera::compiler::eval
