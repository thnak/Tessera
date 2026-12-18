// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::eval {

struct Value;
using List = std::vector<Value>;

struct Null {
    [[nodiscard]] bool operator==(const Null&) const = default;
};

// A record value (ADR-051 slice 5). Declared here and defined below `Value`, because a field holds
// a `Value` by value and `Value` holds a `Record` by value: the cycle is broken by making the
// variant's alternative a pointer-free forward declaration that is completed before any use.
//
// `type` is the declared record name (`Size`), which is what the IR carries and what a diagnostic
// names. `fields` are in the record type's member order, which is the order the IR validator
// enforced and the order the generated aggregate uses.
struct Record;

// A map value (ADR-111 item 4): the keyed collection `map<string,V>`, insertion-ordered like the
// generated `StringMap<V>`. `entries` is the order the keys iterate in; a repeated key keeps its
// first position and its last value. `zero` is the value an absent key reads: the IR rule makes a
// map read total with the zero value of `V`, which the evaluator derives from the map's entries
// or from the declared state type the preview seeds.
struct MapValue;

// ADR-140 section 2 (#1796): the dynamic value model.
//   * `JsonValue`: an unknown/JSON tree of null, bool, number, string, array and object (the data
//     from outside the unit: a model, a service, `JSON.parse`). Immutable and reference-counted.
//   * `TupleValue`: a heterogeneous tuple `[T1, T2, ...]`, immutable and reference-counted.
//   * `CastFailure`: the value a checked cast produces when the input does not fit the declared
//     target type; a value, never an exception or undefined behavior.
struct JsonValue;
struct TupleValue;
struct CastFailure;

struct Value {
    std::variant<Null, bool, std::int32_t, double, std::string, List, std::shared_ptr<Record>,
                 std::shared_ptr<MapValue>, std::shared_ptr<JsonValue>, std::shared_ptr<TupleValue>,
                 std::shared_ptr<CastFailure>>
        data;

    [[nodiscard]] static Value null();
    [[nodiscard]] static Value of_bool(bool value);
    [[nodiscard]] static Value of_int(std::int32_t value);
    [[nodiscard]] static Value of_float(double value);
    [[nodiscard]] static Value of_string(std::string value);
    [[nodiscard]] static Value of_list(List value);
    [[nodiscard]] static Value of_record(Record value);
    [[nodiscard]] static Value of_map(MapValue value);
    [[nodiscard]] static Value of_json(JsonValue value);
    [[nodiscard]] static Value of_tuple(TupleValue value);
    [[nodiscard]] static Value of_cast_failure(CastFailure value);

    [[nodiscard]] const bool* as_bool() const noexcept {
        return std::get_if<bool>(&data);
    }
    [[nodiscard]] const std::int32_t* as_int() const noexcept {
        return std::get_if<std::int32_t>(&data);
    }
    [[nodiscard]] const double* as_float() const noexcept {
        return std::get_if<double>(&data);
    }
    [[nodiscard]] const std::string* as_string() const noexcept {
        return std::get_if<std::string>(&data);
    }
    [[nodiscard]] const List* as_list() const noexcept {
        return std::get_if<List>(&data);
    }
    [[nodiscard]] const Record* as_record() const noexcept;
    [[nodiscard]] const MapValue* as_map() const noexcept;
    [[nodiscard]] const JsonValue* as_json() const noexcept;
    [[nodiscard]] const TupleValue* as_tuple() const noexcept;
    [[nodiscard]] const CastFailure* as_cast_failure() const noexcept;
    [[nodiscard]] bool is_number() const noexcept {
        return as_int() != nullptr || as_float() != nullptr;
    }
    [[nodiscard]] bool is_null() const noexcept {
        return std::holds_alternative<Null>(data);
    }
    // The number as a double (an int converts exactly); only meaningful when is_number().
    [[nodiscard]] double number() const noexcept;
};

// One field of a record value: the member name and its value, in the record type's member order.
// The name is kept because the evaluator has no type table: a dotted read (`state.count`) resolves
// by name, and `describe` prints the names.
struct RecordField {
    std::string name;
    Value value;
};

struct Record {
    std::string type;
    std::vector<RecordField> fields;

    [[nodiscard]] const Value* find(std::string_view name) const noexcept {
        for (const RecordField& field : fields) {
            if (field.name == name) {
                return &field.value;
            }
        }
        return nullptr;
    }
};

inline const Record* Value::as_record() const noexcept {
    const auto* held = std::get_if<std::shared_ptr<Record>>(&data);
    return held == nullptr ? nullptr : held->get();
}

struct MapValue {
    std::vector<std::pair<std::string, Value>> entries;
    // The zero value of the map's element type, when known (seeded from a declared `map<string,V>`
    // state or inferred from a literal's values); nullopt means an absent read has no value yet.
    std::optional<Value> zero;

    [[nodiscard]] const Value* find(std::string_view key) const noexcept {
        for (const auto& entry : entries) {
            if (entry.first == key) {
                return &entry.second;
            }
        }
        return nullptr;
    }
};

inline const MapValue* Value::as_map() const noexcept {
    const auto* held = std::get_if<std::shared_ptr<MapValue>>(&data);
    return held == nullptr ? nullptr : held->get();
}

// An unknown/JSON tree (ADR-140 section 2). `kind` selects which payload field is live: `boolean`,
// `number`, `text`, `items` (array) or `members` (object, insertion order; a duplicate key is
// last-wins, as in JSON.parse).
struct JsonValue {
    enum class Kind : std::uint8_t { Null, Bool, Number, String, Array, Object };
    Kind kind = Kind::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<Value> items;
    std::vector<std::pair<std::string, Value>> members;

    [[nodiscard]] const Value* find(std::string_view key) const noexcept {
        for (auto member = members.rbegin(); member != members.rend(); ++member) {
            if (member->first == key) {
                return &member->second;
            }
        }
        return nullptr;
    }
};

inline const JsonValue* Value::as_json() const noexcept {
    const auto* held = std::get_if<std::shared_ptr<JsonValue>>(&data);
    return held == nullptr ? nullptr : held->get();
}

// A heterogeneous tuple value (ADR-140 section 2).
struct TupleValue {
    std::vector<Value> elements;
};

inline const TupleValue* Value::as_tuple() const noexcept {
    const auto* held = std::get_if<std::shared_ptr<TupleValue>>(&data);
    return held == nullptr ? nullptr : held->get();
}

// A failed checked cast, as a value (ADR-140 section 2): the target type and why the input did not
// fit. `identical` compares both fields so two failed casts of the same shape are equal.
struct CastFailure {
    std::string expected;
    std::string reason;
};

inline const CastFailure* Value::as_cast_failure() const noexcept {
    const auto* held = std::get_if<std::shared_ptr<CastFailure>>(&data);
    return held == nullptr ? nullptr : held->get();
}

// Same type and same value, for comparing the state of two runs: unlike `==` on floats, two NaNs
// are identical, and 0.0 and -0.0 are not.
[[nodiscard]] bool identical(const Value& a, const Value& b);

// Type name as the IR spells it (`int`, `float`, `bool`, `string`, `list`, `null`).
[[nodiscard]] std::string_view type_name(const Value& value);

// ADR-140 section 2 (#1796): the JavaScript `typeof` result for a value: `"string"`, `"number"`,
// `"boolean"` or `"object"` (null, arrays, tuples, records, maps and JSON objects/arrays alike).
// Use `is_array_value` to separate arrays from objects.
[[nodiscard]] std::string_view typeof_name(const Value& value);

// ADR-140 section 2 (#1796): `Array.isArray` — true for a list, a tuple and a JSON array.
[[nodiscard]] bool is_array_value(const Value& value) noexcept;

// A readable form for diagnostics: ints and floats as in templates, strings quoted, lists in
// brackets.
[[nodiscard]] std::string describe(const Value& value);

} // namespace tessera::compiler::eval
