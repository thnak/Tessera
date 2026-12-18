// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): `Object` operations of the interpreter standard library. A plain
// object is the JSON object value (`JsonValue` of kind Object, insertion-ordered); `objectMerge`
// and `objectFromEntries` also read records and maps so a spread or `Object.entries` works on
// any object-like value. All operations are pure copies.

#include "stdlib_internal.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::eval::detail {
namespace {

using Members = std::vector<std::pair<std::string, Value>>;

bool over_budget(std::size_t max_bytes, std::size_t bytes) {
    return max_bytes != 0 && bytes > max_bytes;
}

std::size_t member_bytes(const std::string& key, const Value& value, std::size_t max_bytes) {
    return key.size() + value_bytes(value, max_bytes);
}

void add_member(JsonValue& object, std::string key, Value value) {
    for (auto& member : object.members) {
        if (member.first == key) {
            member.second = std::move(value);
            return;
        }
    }
    object.members.emplace_back(std::move(key), std::move(value));
}

std::expected<std::size_t, EvalError> append_entries(const Value& source, JsonValue& out,
                                                     std::string_view name) {
    std::size_t added = 0;
    if (source.is_null()) {
        return added; // `{...null}` is empty, as in JavaScript
    }
    if (const JsonValue* json = source.as_json()) {
        if (json->kind == JsonValue::Kind::Object) {
            for (const auto& member : json->members) {
                added += member.first.size() + 16;
                add_member(out, member.first, member.second);
            }
        }
        return added;
    }
    if (const Record* record = source.as_record()) {
        for (const RecordField& field : record->fields) {
            added += field.name.size() + 16;
            add_member(out, field.name, field.value);
        }
        return added;
    }
    if (const MapValue* map = source.as_map()) {
        for (const auto& entry : map->entries) {
            added += entry.first.size() + 16;
            add_member(out, entry.first, entry.second);
        }
        return added;
    }
    return type_error(name, "an object, record or map");
}

std::expected<Members, EvalError> object_members(const Value& source, std::string_view name) {
    Members members;
    if (const JsonValue* json = source.as_json()) {
        if (json->kind == JsonValue::Kind::Object) {
            for (const auto& member : json->members) {
                members.push_back(member);
            }
        }
        return members;
    }
    if (const Record* record = source.as_record()) {
        for (const RecordField& field : record->fields) {
            members.emplace_back(field.name, field.value);
        }
        return members;
    }
    if (const MapValue* map = source.as_map()) {
        for (const auto& entry : map->entries) {
            members.push_back(entry);
        }
        return members;
    }
    return type_error(name, "an object, record or map");
}

std::expected<Value, EvalError> object_of(std::span<const Value> args, std::size_t max_bytes) {
    if (args.size() % 2 != 0) {
        return arity("objectOf", "string key and value pairs");
    }
    JsonValue out;
    out.kind = JsonValue::Kind::Object;
    std::size_t bytes = 16;
    for (std::size_t i = 0; i < args.size(); i += 2) {
        auto key = string_from_value(args[i]);
        if (!key) {
            return std::unexpected(std::move(key.error()));
        }
        bytes += member_bytes(*key, args[i + 1], max_bytes);
        if (over_budget(max_bytes, bytes)) {
            return byte_budget("objectOf");
        }
        add_member(out, std::move(*key), args[i + 1]);
    }
    return Value::of_json(std::move(out));
}

std::expected<Value, EvalError> object_merge(std::span<const Value> args, std::size_t max_bytes) {
    JsonValue out;
    out.kind = JsonValue::Kind::Object;
    std::size_t bytes = 16;
    for (const Value& source : args) {
        auto done = append_entries(source, out, "objectMerge");
        if (!done) {
            return std::unexpected(std::move(done.error()));
        }
        const std::size_t added = *done;
        const std::size_t nested = value_bytes(source, max_bytes);
        bytes += added + (max_bytes != 0 ? nested / 2 : 0);
        if (over_budget(max_bytes, bytes) || (max_bytes != 0 && nested > max_bytes)) {
            return byte_budget("objectMerge");
        }
    }
    return Value::of_json(std::move(out));
}

std::expected<Value, EvalError> object_entries(const Value& source) {
    auto members = object_members(source, "objectEntries");
    if (!members) {
        return std::unexpected(std::move(members.error()));
    }
    List out;
    out.reserve(members->size());
    for (auto& member : *members) {
        List pair;
        pair.push_back(Value::of_string(std::move(member.first)));
        pair.push_back(std::move(member.second));
        out.push_back(Value::of_list(std::move(pair)));
    }
    return Value::of_list(std::move(out));
}

std::expected<Value, EvalError> object_from_entries(const Value& source, std::size_t max_bytes) {
    List owned;
    const List* pairs = list_view(source, owned);
    if (pairs == nullptr) {
        return type_error("objectFromEntries", "a list of key/value pairs");
    }
    JsonValue out;
    out.kind = JsonValue::Kind::Object;
    std::size_t bytes = 16;
    for (const Value& pair_value : *pairs) {
        List pair_owned;
        const List* pair = list_view(pair_value, pair_owned);
        if (pair == nullptr || pair->size() < 2) {
            return type_error("objectFromEntries", "two-element key/value pairs");
        }
        auto key = string_from_value((*pair)[0]);
        if (!key) {
            return std::unexpected(std::move(key.error()));
        }
        bytes += member_bytes(*key, (*pair)[1], max_bytes);
        if (over_budget(max_bytes, bytes)) {
            return byte_budget("objectFromEntries");
        }
        add_member(out, std::move(*key), (*pair)[1]);
    }
    return Value::of_json(std::move(out));
}

} // namespace

bool is_object_stdlib_function(std::string_view name) noexcept {
    return name == "objectOf" || name == "objectMerge" || name == "objectEntries" ||
           name == "objectFromEntries";
}

std::expected<StdlibOutcome, EvalError>
call_object_stdlib(std::string_view name, std::span<const Value> args, std::size_t max_bytes) {
    if (name == "objectOf") {
        auto result = object_of(args, max_bytes);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result), args.size() / 2};
    }
    if (name == "objectMerge") {
        auto result = object_merge(args, max_bytes);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result), args.size()};
    }
    if (name == "objectEntries") {
        if (args.size() != 1) {
            return arity(name, "one object");
        }
        auto result = object_entries(args[0]);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result), 0};
    }
    if (name == "objectFromEntries") {
        if (args.size() != 1) {
            return arity(name, "one list of pairs");
        }
        auto result = object_from_entries(args[0], max_bytes);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result), 0};
    }
    return fail("TESSERA_IR_EVAL_FUNCTION",
                "`" + std::string(name) + "` is not an object standard-library function");
}

} // namespace tessera::compiler::eval::detail
