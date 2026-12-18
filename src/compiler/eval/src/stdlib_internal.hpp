// SPDX-License-Identifier: MIT

#pragma once

#include "operators.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

// Internal declarations shared by the interpreter standard-library translation units
// (ADR-140 section 3.3, #1798). Not installed.
namespace tessera::compiler::eval::detail {

[[nodiscard]] std::expected<StdlibOutcome, EvalError>
call_array_stdlib(std::string_view name, std::span<const Value> args, std::size_t max_bytes);
[[nodiscard]] std::expected<StdlibOutcome, EvalError>
call_string_stdlib(std::string_view name, std::span<const Value> args, std::size_t max_bytes);
[[nodiscard]] std::expected<StdlibOutcome, EvalError> call_math_stdlib(std::string_view name,
                                                                       std::span<const Value> args);
[[nodiscard]] std::expected<StdlibOutcome, EvalError>
call_number_stdlib(std::string_view name, std::span<const Value> args);
[[nodiscard]] std::expected<StdlibOutcome, EvalError>
call_object_stdlib(std::string_view name, std::span<const Value> args, std::size_t max_bytes);
[[nodiscard]] std::expected<StdlibOutcome, EvalError>
call_json_stdlib(std::string_view name, std::span<const Value> args, std::size_t max_bytes);
[[nodiscard]] bool is_array_stdlib_function(std::string_view name) noexcept;
[[nodiscard]] bool is_string_stdlib_function(std::string_view name) noexcept;
[[nodiscard]] bool is_number_stdlib_function(std::string_view name) noexcept;
[[nodiscard]] bool is_math_stdlib_function(std::string_view name) noexcept;
[[nodiscard]] bool is_object_stdlib_function(std::string_view name) noexcept;
[[nodiscard]] bool is_json_stdlib_function(std::string_view name) noexcept;

// Callback-taking array methods (evaluator_stdlib_collections.cpp). Nullopt when `name` is not a
// collection callback call. Returns a bare Value; callback invocations charge their own budget
// steps through `Evaluator::apply_function`.
[[nodiscard]] std::optional<std::expected<Value, EvalError>>
call_collection_stdlib(Evaluator& evaluator, std::string_view name, std::span<const Value> args,
                       std::size_t depth);

// `arraySlice` (evaluator_stdlib_sequence.cpp).
[[nodiscard]] std::expected<Value, EvalError> collection_slice(std::span<const Value> args);

// `Intl` formatting (evaluator_stdlib_intl.cpp). Nullopt when `name` is not an `Intl` call.
[[nodiscard]] std::optional<std::expected<Value, EvalError>>
call_intl_stdlib(std::string_view name, std::span<const Value> args,
                 std::string_view default_locale, const LocaleCallbacks& callbacks);

// ADR-140 section 3.3 (#1798): UTC civil-time helpers shared by `Date` and `Intl`
// (stdlib_date.cpp). The evaluator has no timezone database: every conversion is UTC and
// deterministic.
struct DateParts {
    std::int64_t year = 1970;
    unsigned month = 1;       // 1..12
    unsigned day = 1;         // 1..31
    unsigned hour = 0;        // 0..23
    unsigned minute = 0;      // 0..59
    unsigned second = 0;      // 0..59
    unsigned millisecond = 0; // 0..999
    unsigned weekday = 4;     // 0 Sunday .. 6 Saturday; 1970-01-01 was Thursday
};
// True for a valid ECMAScript time value: finite and within +/-8.64e15 ms (100,000,000 days).
[[nodiscard]] bool date_time_valid(double epoch_ms) noexcept;
// Truncates toward zero and clamps to the valid range (returns NaN when `epoch_ms` is invalid).
[[nodiscard]] double date_time_clip(double epoch_ms) noexcept;
[[nodiscard]] DateParts date_split(double epoch_ms);
// UTC fields with ECMAScript overflow normalization; a year 0..99 counts as 1900..1999.
[[nodiscard]] double date_from_fields(double year, double month, double day, double hour,
                                      double minute, double second, double millisecond);
// `JSON.stringify` space argument (number -> spaces, string -> first 10 bytes, null/function ->
// none).
[[nodiscard]] std::expected<std::string, EvalError> json_space_gap(const Value& value);
// ISO-8601 `Date` strings (`YYYY-MM-DD`, `YYYY-MM-DDTHH:mm[:ss[.sss]][Z|+HH:MM]`); UTC when no
// zone is given. Nullopt when the text is not a valid date.
[[nodiscard]] std::optional<double> date_parse_iso(std::string_view text);
// `YYYY-MM-DDTHH:mm:ss.sssZ` (or the expanded `+/-YYYYYY` form outside 0000..9999).
[[nodiscard]] std::expected<std::string, EvalError> date_iso_string(const Value& value);

// Shared argument and budget helpers.
[[nodiscard]] inline std::unexpected<EvalError> arity(std::string_view name,
                                                      std::string_view signature) {
    return fail("TESSERA_IR_EVAL_ARITY",
                "`" + std::string(name) + "` takes " + std::string(signature));
}

[[nodiscard]] inline std::unexpected<EvalError> type_error(std::string_view name,
                                                           std::string_view what) {
    return fail("TESSERA_IR_EVAL_TYPE", "`" + std::string(name) + "` needs " + std::string(what));
}

[[nodiscard]] inline std::unexpected<EvalError> byte_budget(std::string_view name) {
    return fail("TESSERA_IR_EVAL_BUDGET",
                "`" + std::string(name) + "` would hold more bytes than the budget allows");
}

[[nodiscard]] inline std::expected<void, EvalError>
check_size(std::string_view name, std::size_t bytes, std::size_t max_bytes) {
    if (max_bytes != 0 && bytes > max_bytes) {
        return byte_budget(name);
    }
    return {};
}

[[nodiscard]] inline std::expected<std::int32_t, EvalError> int_arg(std::string_view name,
                                                                    std::span<const Value> args,
                                                                    std::size_t index,
                                                                    std::string_view signature) {
    if (index >= args.size() || args[index].as_int() == nullptr) {
        if (index >= args.size()) {
            return arity(name, signature);
        }
        return type_error(name, "an int at position " + std::to_string(index + 1));
    }
    return *args[index].as_int();
}

[[nodiscard]] inline std::expected<double, EvalError> number_arg(std::string_view name,
                                                                 std::span<const Value> args,
                                                                 std::size_t index,
                                                                 std::string_view signature) {
    if (index >= args.size()) {
        return arity(name, signature);
    }
    if (!args[index].is_number()) {
        return type_error(name, "numbers");
    }
    return args[index].number();
}

[[nodiscard]] inline std::expected<const std::string*, EvalError>
string_arg(std::string_view name, std::span<const Value> args, std::size_t index,
           std::string_view signature) {
    if (index >= args.size()) {
        return arity(name, signature);
    }
    const std::string* text = args[index].as_string();
    if (text == nullptr) {
        return type_error(name, "a string at position " + std::to_string(index + 1));
    }
    return text;
}

// UTF-8 helpers: string lengths/indexes count code points, matching `length` (ir-v1-expr.md
// section 4.2). Invalid bytes advance by one and count one, so the operations stay total.
[[nodiscard]] inline std::size_t utf8_length(std::string_view text) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        std::size_t width = 1;
        if ((lead & 0xE0U) == 0xC0U) {
            width = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
            width = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
            width = 4;
        }
        width = std::min(width, text.size() - i);
        i += width;
        ++count;
    }
    return count;
}

// Byte offset of code point `index` (0 <= index <= utf8_length) and the width of that code
// point. Nullopt when index is out of range.
[[nodiscard]] inline std::optional<std::pair<std::size_t, std::size_t>>
utf8_span(std::string_view text, std::size_t index) {
    std::size_t at = 0;
    std::size_t ordinal = 0;
    while (at < text.size()) {
        const unsigned char lead = static_cast<unsigned char>(text[at]);
        std::size_t width = 1;
        if ((lead & 0xE0U) == 0xC0U) {
            width = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
            width = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
            width = 4;
        }
        width = std::min(width, text.size() - at);
        if (ordinal == index) {
            return std::pair{at, width};
        }
        at += width;
        ++ordinal;
    }
    if (ordinal == index) {
        return std::pair{text.size(), std::size_t{0}};
    }
    return std::nullopt;
}

[[nodiscard]] inline std::uint32_t utf8_decode_unit(std::string_view unit) {
    if (unit.empty()) {
        return 0;
    }
    const unsigned char lead = static_cast<unsigned char>(unit[0]);
    if ((lead & 0x80U) == 0) {
        return lead;
    }
    std::uint32_t value = lead & (lead < 0xE0U ? 0x1FU : (lead < 0xF0U ? 0x0FU : 0x07U));
    for (std::size_t i = 1; i < unit.size(); ++i) {
        value = (value << 6U) | (static_cast<unsigned char>(unit[i]) & 0x3FU);
    }
    return value;
}

[[nodiscard]] inline std::string utf8_encode(std::uint32_t code_point) {
    std::string out;
    if (code_point <= 0x7FU) {
        out.push_back(static_cast<char>(code_point));
    } else if (code_point <= 0x7FFU) {
        out.push_back(static_cast<char>(0xC0U | (code_point >> 6U)));
        out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
    } else if (code_point <= 0xFFFFU) {
        out.push_back(static_cast<char>(0xE0U | (code_point >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (code_point >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((code_point >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((code_point >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (code_point & 0x3FU)));
    }
    return out;
}

// Equality shared by `includes`, `indexOf`/`lastIndexOf`: numbers compare by value (so 0.0 and
// -0.0 match), everything else by structural identity.
[[nodiscard]] inline bool values_same(const Value& a, const Value& b) {
    return a.is_number() && b.is_number() ? a.number() == b.number() : identical(a, b);
}

[[nodiscard]] inline bool is_json_array(const Value& value) noexcept {
    const JsonValue* json = value.as_json();
    return json != nullptr && json->kind == JsonValue::Kind::Array;
}

[[nodiscard]] inline bool is_null_like(const Value& value) noexcept {
    if (value.is_null()) {
        return true;
    }
    const JsonValue* json = value.as_json();
    return json != nullptr && json->kind == JsonValue::Kind::Null;
}

[[nodiscard]] inline bool is_json_object(const Value& value) noexcept {
    const JsonValue* json = value.as_json();
    return json != nullptr && json->kind == JsonValue::Kind::Object;
}

// A list view: `Value`'s list or a JSON array's items. `owned` receives the converted list when
// the source is a JSON array. Returns null when `value` is neither.
[[nodiscard]] inline const List* list_view(const Value& value, List& owned) {
    if (const List* list = value.as_list()) {
        return list;
    }
    if (const JsonValue* json = value.as_json();
        json != nullptr && json->kind == JsonValue::Kind::Array) {
        owned = json->items;
        return &owned;
    }
    if (const TupleValue* tuple = value.as_tuple()) {
        owned = tuple->elements;
        return &owned;
    }
    return nullptr;
}

} // namespace tessera::compiler::eval::detail
