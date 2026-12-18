// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): `JSON.parse`/`JSON.stringify`, `String(x)` and the text of JSON
// values. Parsing is strict RFC 8259, bounded in depth and value bytes, and charges budget steps
// for every value and token it reads. No locale or wall clock is involved.

#include "stdlib_internal.hpp"
#include "tessera/compiler/eval/number_text.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::eval::detail {
namespace {

constexpr std::size_t kMaxJsonDepth = 128;

void escape_string(std::string_view text, std::string& out) {
    out.push_back('"');
    for (const char raw : text) {
        const auto c = static_cast<unsigned char>(raw);
        switch (c) {
        case '"':
            out.append("\\\"");
            break;
        case '\\':
            out.append("\\\\");
            break;
        case '\b':
            out.append("\\b");
            break;
        case '\f':
            out.append("\\f");
            break;
        case '\n':
            out.append("\\n");
            break;
        case '\r':
            out.append("\\r");
            break;
        case '\t':
            out.append("\\t");
            break;
        default:
            if (c < 0x20U) {
                static constexpr char kHex[] = "0123456789abcdef";
                out.append("\\u00");
                out.push_back(kHex[(c >> 4U) & 0xFU]);
                out.push_back(kHex[c & 0xFU]);
            } else {
                out.push_back(raw);
            }
            break;
        }
    }
    out.push_back('"');
}

class Writer {
public:
    Writer(std::string& out, std::string_view unit, std::size_t max_bytes, std::size_t& steps)
        : out_(out),
          unit_(unit),
          max_bytes_(max_bytes),
          steps_(steps) {}

    std::expected<bool, EvalError> write(const Value& value, std::size_t depth) {
        if (depth > kMaxJsonDepth) {
            return fail("TESSERA_IR_EVAL_JSON", "JSON value nests deeper than 128 levels");
        }
        ++steps_;
        auto append = [&](std::string_view text) -> std::expected<void, EvalError> {
            if (max_bytes_ != 0 && out_.size() + text.size() > max_bytes_) {
                return byte_budget("jsonStringify");
            }
            out_.append(text);
            return {};
        };
        if (value.is_null()) {
            if (auto ok = append("null"); !ok) {
                return std::unexpected(std::move(ok.error()));
            }
            return true;
        }
        if (const bool* flag = value.as_bool()) {
            if (auto ok = append(*flag ? "true" : "false"); !ok) {
                return std::unexpected(std::move(ok.error()));
            }
            return true;
        }
        if (const std::int32_t* integer = value.as_int()) {
            if (auto ok = append(int_text(*integer)); !ok) {
                return std::unexpected(std::move(ok.error()));
            }
            return true;
        }
        if (const double* number = value.as_float()) {
            if (!std::isfinite(*number)) {
                if (auto ok = append("null"); !ok) {
                    return std::unexpected(std::move(ok.error()));
                }
                return true;
            }
            const double normalized = *number == 0.0 ? 0.0 : *number;
            if (auto ok = append(float_text(normalized)); !ok) {
                return std::unexpected(std::move(ok.error()));
            }
            return true;
        }
        if (const std::string* text = value.as_string()) {
            return append_string(*text);
        }
        if (const DateValue* date = value.as_date()) {
            if (!date_time_valid(date->epoch_ms)) {
                if (auto ok = append("null"); !ok) {
                    return std::unexpected(std::move(ok.error()));
                }
                return true;
            }
            auto iso = date_iso_string(value);
            if (!iso) {
                return std::unexpected(std::move(iso.error()));
            }
            return append_string(*iso);
        }
        if (const List* list = value.as_list()) {
            return write_array(*list, depth);
        }
        if (const TupleValue* tuple = value.as_tuple()) {
            return write_array(tuple->elements, depth);
        }
        if (const JsonValue* json = value.as_json()) {
            return write_json(*json, depth);
        }
        if (const Record* record = value.as_record()) {
            std::vector<std::pair<std::string_view, const Value*>> members;
            members.reserve(record->fields.size());
            for (const RecordField& field : record->fields) {
                members.emplace_back(field.name, &field.value);
            }
            return write_object(members, depth);
        }
        if (const MapValue* map = value.as_map()) {
            std::vector<std::pair<std::string_view, const Value*>> members;
            members.reserve(map->entries.size());
            for (const auto& entry : map->entries) {
                members.emplace_back(entry.first, &entry.second);
            }
            return write_object(members, depth);
        }
        return false; // functions, elements and cast failures are not JSON values
    }

private:
    std::expected<bool, EvalError> append_string(std::string_view text) {
        std::string quoted;
        escape_string(text, quoted);
        if (max_bytes_ != 0 && out_.size() + quoted.size() > max_bytes_) {
            return byte_budget("jsonStringify");
        }
        out_.append(quoted);
        ++steps_;
        return true;
    }

    void newline(std::size_t depth) {
        if (!unit_.empty()) {
            out_.push_back('\n');
            out_.append(unit_.size() * depth, ' ');
        }
    }

    template<typename Container>
    std::expected<bool, EvalError> write_array(const Container& items, std::size_t depth) {
        out_.push_back('[');
        bool first = true;
        for (const Value& item : items) {
            if (!first) {
                out_.push_back(',');
            }
            first = false;
            newline(depth + 1);
            auto written = write(item, depth + 1);
            if (!written) {
                return std::unexpected(std::move(written.error()));
            }
            if (!*written) {
                out_.append("null");
            }
            if (max_bytes_ != 0 && out_.size() > max_bytes_) {
                return byte_budget("jsonStringify");
            }
        }
        if (!first) {
            newline(depth);
        }
        out_.push_back(']');
        return true;
    }

    static bool serializable(const Value& value) noexcept {
        return value.as_function() == nullptr && value.as_element() == nullptr &&
               value.as_cast_failure() == nullptr;
    }

    std::expected<bool, EvalError>
    write_object(std::span<const std::pair<std::string_view, const Value*>> members,
                 std::size_t depth) {
        out_.push_back('{');
        bool first = true;
        for (const auto& [name, value] : members) {
            if (!serializable(*value)) {
                continue; // undefined properties are omitted, as in JSON.stringify
            }
            if (!first) {
                out_.push_back(',');
            }
            first = false;
            newline(depth + 1);
            auto key = append_string(name);
            if (!key) {
                return std::unexpected(std::move(key.error()));
            }
            out_.push_back(':');
            if (!unit_.empty()) {
                out_.push_back(' ');
            }
            auto written = write(*value, depth + 1);
            if (!written) {
                return std::unexpected(std::move(written.error()));
            }
            if (max_bytes_ != 0 && out_.size() > max_bytes_) {
                return byte_budget("jsonStringify");
            }
        }
        if (!first) {
            newline(depth);
        }
        out_.push_back('}');
        return true;
    }

    std::expected<bool, EvalError> write_json(const JsonValue& json, std::size_t depth) {
        // JsonValue members are Values; route through `write` without copying by wrapping a view
        // is not possible, so each member value is written directly via a temporary Value needed
        // by the recursive writer. The tree is shared and immutable, so the copies are shallow.
        switch (json.kind) {
        case JsonValue::Kind::Null:
            out_.append("null");
            return true;
        case JsonValue::Kind::Bool:
            out_.append(json.boolean ? "true" : "false");
            return true;
        case JsonValue::Kind::Number: {
            const Value number = Value::of_float(json.number);
            return write(number, depth);
        }
        case JsonValue::Kind::String:
            return append_string(json.text);
        case JsonValue::Kind::Array: {
            out_.push_back('[');
            bool first = true;
            for (const Value& item : json.items) {
                if (!first) {
                    out_.push_back(',');
                }
                first = false;
                newline(depth + 1);
                auto written = write(item, depth + 1);
                if (!written) {
                    return std::unexpected(std::move(written.error()));
                }
                if (!*written) {
                    out_.append("null");
                }
                if (max_bytes_ != 0 && out_.size() > max_bytes_) {
                    return byte_budget("jsonStringify");
                }
            }
            if (!first) {
                newline(depth);
            }
            out_.push_back(']');
            return true;
        }
        case JsonValue::Kind::Object: {
            std::vector<std::pair<std::string_view, const Value*>> members;
            members.reserve(json.members.size());
            for (const auto& member : json.members) {
                members.emplace_back(member.first, &member.second);
            }
            return write_object(members, depth);
        }
        }
        return false;
    }

    std::string& out_;
    std::string_view unit_;
    std::size_t max_bytes_ = 0;
    std::size_t& steps_;
};

std::expected<std::string, EvalError> array_text(const Value& value, std::size_t depth);

std::expected<std::string, EvalError> string_from_value_depth(const Value& value,
                                                              std::size_t depth) {
    if (depth > kMaxJsonDepth) {
        return fail("TESSERA_IR_EVAL_TYPE", "`String` nests deeper than 128 levels");
    }
    if (value.is_null()) {
        return std::string("null");
    }
    if (const bool* flag = value.as_bool()) {
        return std::string(*flag ? "true" : "false");
    }
    if (const std::int32_t* integer = value.as_int()) {
        return int_text(*integer);
    }
    if (const double* number = value.as_float()) {
        return float_text(*number);
    }
    if (const std::string* text = value.as_string()) {
        return *text;
    }
    if (value.as_date() != nullptr) {
        auto iso = date_iso_string(value);
        return iso ? std::move(*iso) : std::string("Invalid Date");
    }
    if (value.as_list() != nullptr || value.as_tuple() != nullptr) {
        return array_text(value, depth);
    }
    if (const JsonValue* json = value.as_json()) {
        switch (json->kind) {
        case JsonValue::Kind::Null:
            return std::string("null");
        case JsonValue::Kind::Bool:
            return std::string(json->boolean ? "true" : "false");
        case JsonValue::Kind::Number:
            return float_text(json->number);
        case JsonValue::Kind::String:
            return json->text;
        case JsonValue::Kind::Array:
            return array_text(value, depth);
        case JsonValue::Kind::Object:
            break;
        }
    }
    if (value.as_record() != nullptr || value.as_map() != nullptr || is_json_object(value)) {
        std::size_t steps = 0;
        return json_stringify_value(value, 0, {}, 0, steps);
    }
    return fail("TESSERA_IR_EVAL_TYPE", "`String` cannot convert this value");
}

std::expected<std::string, EvalError> array_text(const Value& value, std::size_t depth) {
    List owned;
    if (value.as_list() == nullptr && value.as_tuple() == nullptr && !is_json_array(value)) {
        return fail("TESSERA_IR_EVAL_TYPE", "`String` needs an array");
    }
    const List* items = list_view(value, owned);
    std::string out;
    for (std::size_t i = 0; i < items->size(); ++i) {
        if (i != 0) {
            out.push_back(',');
        }
        const Value& item = (*items)[i];
        if (is_null_like(item) || item.as_function() != nullptr || item.as_element() != nullptr ||
            item.as_cast_failure() != nullptr) {
            continue;
        }
        auto part = string_from_value_depth(item, depth + 1);
        if (!part) {
            return std::unexpected(std::move(part.error()));
        }
        out.append(*part);
    }
    return out;
}

} // namespace

std::expected<std::string, EvalError> json_space_gap(const Value& value) {
    if (value.is_null() || value.as_function() != nullptr) {
        return std::string();
    }
    if (const std::int32_t* count = value.as_int()) {
        return std::string(static_cast<std::size_t>(std::clamp(*count, 0, 10)), ' ');
    }
    if (const double* number = value.as_float()) {
        const int count = std::isfinite(*number)
                              ? static_cast<int>(std::clamp<double>(std::trunc(*number), 0, 10))
                              : 0;
        return std::string(static_cast<std::size_t>(count), ' ');
    }
    if (const std::string* text = value.as_string()) {
        return text->substr(0, 10);
    }
    return fail("TESSERA_IR_EVAL_TYPE", "`jsonStringify` space must be a number, a string or null");
}

std::expected<std::string, EvalError> string_from_value(const Value& value) {
    return string_from_value_depth(value, 0);
}

std::expected<std::string, EvalError> json_stringify_value(const Value& value, int indent,
                                                           std::string_view gap,
                                                           std::size_t max_bytes,
                                                           std::size_t& steps) {
    std::string unit;
    if (!gap.empty()) {
        unit = std::string(gap.substr(0, 10));
    } else if (indent > 0) {
        unit = std::string(static_cast<std::size_t>(std::clamp(indent, 0, 10)), ' ');
    }
    std::string out;
    Writer writer(out, unit, max_bytes, steps);
    auto written = writer.write(value, 0);
    if (!written) {
        return std::unexpected(std::move(written.error()));
    }
    if (!*written) {
        return fail("TESSERA_IR_EVAL_TYPE", "`jsonStringify` value is not JSON-serializable");
    }
    return out;
}

} // namespace tessera::compiler::eval::detail
