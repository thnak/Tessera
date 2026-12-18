// SPDX-License-Identifier: MIT

// `map<string,V>` operations in the evaluator (ADR-111 item 4, docs/specs/ir-v1-expr.md section
// 4.2): `mapOf`, `mapGet`, `mapHas`, `mapSet`, `mapDelete`, `mapKeys` and `mapValues`, matching the
// generated
// `tessera::ui::StringMap<V>` semantics (insertion order, first position of a repeated key, last
// value). A map is a value: every write returns a copy. Reads are total, so an absent key reads
// the zero value of the map's element type when known (`MapValue::zero`), else the zero of the
// first entry's type, else null for an empty map whose element type was never known.

#include "operators.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::eval::detail {
namespace {

// The zero value of the type `value` holds. Record zeroes keep their declared type and member
// order; a map zero is an empty map.
Value zero_of(const Value& value) {
    if (value.as_bool() != nullptr) {
        return Value::of_bool(false);
    }
    if (value.as_int() != nullptr) {
        return Value::of_int(0);
    }
    if (value.as_float() != nullptr) {
        return Value::of_float(0.0);
    }
    if (value.as_string() != nullptr) {
        return Value::of_string(std::string());
    }
    if (value.as_list() != nullptr) {
        return Value::of_list({});
    }
    if (value.as_map() != nullptr) {
        return Value::of_map(MapValue{});
    }
    if (const Record* record = value.as_record()) {
        Record zero;
        zero.type = record->type;
        for (const RecordField& field : record->fields) {
            zero.fields.push_back({field.name, zero_of(field.value)});
        }
        return Value::of_record(std::move(zero));
    }
    // ADR-140 section 2 (#1796): the zero of a JSON value is null, of a tuple an empty tuple.
    if (value.as_json() != nullptr) {
        return Value::null();
    }
    if (value.as_tuple() != nullptr) {
        return Value::of_tuple(TupleValue{});
    }
    return Value::null();
}

void assign_entry(MapValue& map, std::string key, Value value) {
    if (!map.zero) {
        map.zero = zero_of(value);
    }
    for (auto& entry : map.entries) {
        if (entry.first == key) {
            entry.second = std::move(value);
            return;
        }
    }
    map.entries.emplace_back(std::move(key), std::move(value));
}

} // namespace

std::optional<std::expected<Value, EvalError>> call_map_function(std::string_view name,
                                                                 std::span<const Value> args) {
    if (name == "mapOf") {
        if (args.size() % 2 != 0) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_ARITY",
                          "`mapOf` takes string key and value pairs, one value for every key"});
        }
        MapValue map;
        for (std::size_t i = 0; i < args.size(); i += 2) {
            const std::string* key = args[i].as_string();
            if (key == nullptr) {
                return std::unexpected(
                    EvalError{"TESSERA_IR_EVAL_TYPE", "a `mapOf` key must be a string"});
            }
            assign_entry(map, *key, args[i + 1]);
        }
        return Value::of_map(std::move(map));
    }
    if (name == "mapGet" || name == "mapHas") {
        if (args.size() != 2) {
            return std::unexpected(EvalError{"TESSERA_IR_EVAL_ARITY",
                                             "`" + std::string(name) + "` takes a map and a key"});
        }
        const std::string* key = args[1].as_string();
        if (key == nullptr) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_TYPE", "a `" + std::string(name) + "` key is a string"});
        }
        // ADR-140 section 2 (#1796): `key in value` narrows a record or JSON object too.
        if (const Record* record = args[0].as_record()) {
            if (name == "mapHas") {
                return Value::of_bool(record->find(*key) != nullptr);
            }
            if (const Value* found = record->find(*key)) {
                return *found;
            }
            return Value::null();
        }
        if (const JsonValue* json = args[0].as_json()) {
            if (json->kind == JsonValue::Kind::Object) {
                if (name == "mapHas") {
                    return Value::of_bool(json->find(*key) != nullptr);
                }
                if (const Value* found = json->find(*key)) {
                    return *found;
                }
                return Value::null();
            }
            return Value::of_bool(false);
        }
        const MapValue* map = args[0].as_map();
        if (map == nullptr) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_TYPE", "`" + std::string(name) + "` needs a map, got " +
                                                      std::string(type_name(args[0]))});
        }
        if (name == "mapHas") {
            return Value::of_bool(map->find(*key) != nullptr);
        }
        if (const Value* found = map->find(*key)) {
            return *found;
        }
        if (map->zero) {
            return *map->zero;
        }
        if (!map->entries.empty()) {
            return zero_of(map->entries.front().second);
        }
        return Value::null();
    }
    if (name == "mapSet") {
        if (args.size() != 3) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_ARITY", "`mapSet` takes a map, a key and a value"});
        }
        const MapValue* map = args[0].as_map();
        const std::string* key = args[1].as_string();
        if (map == nullptr || key == nullptr) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_TYPE", "`mapSet` needs a map and a string key"});
        }
        MapValue copy = *map;
        assign_entry(copy, *key, args[2]);
        return Value::of_map(std::move(copy));
    }
    if (name == "mapDelete") {
        if (args.size() != 2) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_ARITY", "`mapDelete` takes a map and a key"});
        }
        const MapValue* map = args[0].as_map();
        const std::string* key = args[1].as_string();
        if (map == nullptr || key == nullptr) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_TYPE", "`mapDelete` needs a map and a string key"});
        }
        MapValue copy;
        copy.zero = map->zero;
        for (const auto& entry : map->entries) {
            if (entry.first != *key) {
                copy.entries.push_back(entry);
            }
        }
        return Value::of_map(std::move(copy));
    }
    if (name == "mapKeys" || name == "mapValues") {
        if (args.size() != 1) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_ARITY", "`" + std::string(name) + "` takes one map"});
        }
        const bool keys = name == "mapKeys";
        // ADR-140 section 3.3 (#1798): `Object.keys`/`Object.values` share these names, and an
        // interpreted object may be a map, a record or a JSON object (or a JSON array, whose keys
        // are its decimal indexes).
        if (const Record* record = args[0].as_record()) {
            List out;
            out.reserve(record->fields.size());
            for (const RecordField& field : record->fields) {
                out.push_back(keys ? Value::of_string(field.name) : field.value);
            }
            return Value::of_list(std::move(out));
        }
        if (const JsonValue* json = args[0].as_json()) {
            List out;
            if (json->kind == JsonValue::Kind::Object) {
                out.reserve(json->members.size());
                for (const auto& member : json->members) {
                    out.push_back(keys ? Value::of_string(member.first) : member.second);
                }
                return Value::of_list(std::move(out));
            }
            if (json->kind == JsonValue::Kind::Array) {
                out.reserve(json->items.size());
                for (std::size_t i = 0; i < json->items.size(); ++i) {
                    out.push_back(keys ? Value::of_string(std::to_string(i)) : json->items[i]);
                }
                return Value::of_list(std::move(out));
            }
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_TYPE", "`" + std::string(name) +
                                                      "` needs a map, record, "
                                                      "object or array, got " +
                                                      std::string(type_name(args[0]))});
        }
        const MapValue* map = args[0].as_map();
        if (map == nullptr) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_TYPE", "`" + std::string(name) + "` needs a map, got " +
                                                      std::string(type_name(args[0]))});
        }
        List out;
        out.reserve(map->entries.size());
        for (const auto& entry : map->entries) {
            if (keys) {
                out.push_back(Value::of_string(entry.first));
            } else {
                out.push_back(entry.second);
            }
        }
        return Value::of_list(std::move(out));
    }
    return std::nullopt;
}

} // namespace tessera::compiler::eval::detail
