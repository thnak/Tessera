// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): the Number conversion/parsing helpers of the interpreter standard
// library (Number(x), parseInt, parseFloat, toString). Radix conversion is limited to integers.

#include "stdlib_internal.hpp"
#include "tessera/compiler/eval/number_text.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::eval::detail {
namespace {

std::string ascii_trim(std::string_view text) {
    while (!text.empty() &&
           (text.front() == ' ' || text.front() == '\t' || text.front() == '\n' ||
            text.front() == '\r' || text.front() == '\f' || text.front() == '\v')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\n' ||
                             text.back() == '\r' || text.back() == '\f' || text.back() == '\v')) {
        text.remove_suffix(1);
    }
    return std::string(text);
}

bool valid_radix(std::int32_t radix) {
    return (radix >= 2 && radix <= 36) || radix == 0;
}

std::int32_t digit_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'z') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'Z') {
        return 10 + (c - 'A');
    }
    return -1;
}

Value number_from_text(std::string_view text) {
    const std::string body = ascii_trim(text);
    if (body.empty()) {
        return Value::of_int(0);
    }
    if (body == "Infinity" || body == "+Infinity") {
        return Value::of_float(std::numeric_limits<double>::infinity());
    }
    if (body == "-Infinity") {
        return Value::of_float(-std::numeric_limits<double>::infinity());
    }
    std::size_t at = 0;
    bool negative = false;
    if (body[at] == '+' || body[at] == '-') {
        negative = body[at] == '-';
        ++at;
    }
    if (at + 1 < body.size() && body[at] == '0' && (body[at + 1] == 'x' || body[at + 1] == 'X')) {
        std::uint64_t parsed = 0;
        const auto [ptr, ec] =
            std::from_chars(body.data() + at + 2, body.data() + body.size(), parsed, 16);
        if (ec == std::errc{} && ptr == body.data() + body.size() && !negative) {
            return parsed <= static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())
                       ? Value::of_int(static_cast<std::int32_t>(parsed))
                       : Value::of_float(static_cast<double>(parsed));
        }
        return Value::of_float(std::numeric_limits<double>::quiet_NaN());
    }
    const char* first = body.data() + at;
    const char* last = body.data() + body.size();
    double parsed = 0.0;
    const auto [ptr, ec] = std::from_chars(first, last, parsed);
    if (ec != std::errc{} || ptr != last) {
        return Value::of_float(std::numeric_limits<double>::quiet_NaN());
    }
    if (negative) {
        parsed = -parsed;
    }
    const bool integral_spelling = body.find_first_of(".eEpP") == std::string::npos;
    if (integral_spelling && std::isfinite(parsed) && std::trunc(parsed) == parsed &&
        parsed >= static_cast<double>(std::numeric_limits<std::int32_t>::min()) &&
        parsed <= static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
        return Value::of_int(static_cast<std::int32_t>(parsed));
    }
    return Value::of_float(parsed);
}

std::expected<Value, EvalError> number_from(std::span<const Value> args) {
    if (args.size() != 1) {
        return arity("numberFrom", "one value");
    }
    const Value& value = args[0];
    if (value.as_int() != nullptr || value.as_float() != nullptr) {
        return value;
    }
    if (const bool* flag = value.as_bool()) {
        return Value::of_int(*flag ? 1 : 0);
    }
    if (value.is_null()) {
        return Value::of_int(0);
    }
    if (const DateValue* date = value.as_date()) {
        return Value::of_float(date->epoch_ms);
    }
    if (const std::string* text = value.as_string()) {
        return number_from_text(*text);
    }
    if (const JsonValue* json = value.as_json()) {
        switch (json->kind) {
        case JsonValue::Kind::Null:
            return Value::of_int(0);
        case JsonValue::Kind::Bool:
            return Value::of_int(json->boolean ? 1 : 0);
        case JsonValue::Kind::Number:
            return Value::of_float(json->number);
        case JsonValue::Kind::String:
            return number_from_text(json->text);
        default:
            break;
        }
    }
    return Value::of_float(std::numeric_limits<double>::quiet_NaN());
}

std::expected<Value, EvalError> number_parse_int(std::span<const Value> args) {
    if (args.empty() || args.size() > 2) {
        return arity("numberParseInt", "a string and an optional radix");
    }
    const std::string* text = args[0].as_string();
    if (text == nullptr) {
        return type_error("numberParseInt", "a string");
    }
    std::int32_t radix = 10;
    if (args.size() == 2) {
        if (args[1].as_int() == nullptr) {
            return type_error("numberParseInt", "an int radix");
        }
        radix = *args[1].as_int();
    }
    if (!valid_radix(radix)) {
        return Value::of_float(std::numeric_limits<double>::quiet_NaN());
    }
    const std::string body = ascii_trim(*text);
    std::size_t at = 0;
    bool negative = false;
    if (at < body.size() && (body[at] == '+' || body[at] == '-')) {
        negative = body[at] == '-';
        ++at;
    }
    if ((radix == 0 || radix == 16) && at + 1 < body.size() && body[at] == '0' &&
        (body[at + 1] == 'x' || body[at + 1] == 'X')) {
        radix = 16;
        at += 2;
    }
    if (radix == 0) {
        radix = 10;
    }
    double value = 0.0;
    bool any = false;
    for (; at < body.size(); ++at) {
        const std::int32_t digit = digit_value(body[at]);
        if (digit < 0 || digit >= radix) {
            break;
        }
        any = true;
        value = value * radix + digit;
        if (value > 9007199254740992.0) {
            value = 9007199254740992.0;
        }
    }
    if (!any) {
        return Value::of_float(std::numeric_limits<double>::quiet_NaN());
    }
    if (negative) {
        value = -value;
    }
    if (value >= static_cast<double>(std::numeric_limits<std::int32_t>::min()) &&
        value <= static_cast<double>(std::numeric_limits<std::int32_t>::max())) {
        return Value::of_int(static_cast<std::int32_t>(value));
    }
    return Value::of_float(value);
}

std::expected<Value, EvalError> number_parse_float(std::span<const Value> args) {
    if (args.size() != 1) {
        return arity("numberParseFloat", "one string");
    }
    const std::string* text = args[0].as_string();
    if (text == nullptr) {
        return type_error("numberParseFloat", "a string");
    }
    const std::string body = ascii_trim(*text);
    std::size_t at = 0;
    bool negative = false;
    if (at < body.size() && (body[at] == '+' || body[at] == '-')) {
        negative = body[at] == '-';
        ++at;
    }
    const std::size_t digits_start = at;
    while (at < body.size() && body[at] >= '0' && body[at] <= '9') {
        ++at;
    }
    bool mantissa_digits = at > digits_start;
    if (at < body.size() && body[at] == '.') {
        ++at;
        const std::size_t fraction_start = at;
        while (at < body.size() && body[at] >= '0' && body[at] <= '9') {
            ++at;
        }
        mantissa_digits = mantissa_digits || at > fraction_start;
    }
    if (!mantissa_digits) {
        return Value::of_float(std::numeric_limits<double>::quiet_NaN());
    }
    if (at < body.size() && (body[at] == 'e' || body[at] == 'E')) {
        const std::size_t mark = at++;
        if (at < body.size() && (body[at] == '+' || body[at] == '-')) {
            ++at;
        }
        const std::size_t exp_start = at;
        while (at < body.size() && body[at] >= '0' && body[at] <= '9') {
            ++at;
        }
        if (at == exp_start) {
            at = mark;
        }
    }
    const char* first = body.data();
    const char* last = body.data() + at;
    if (*first == '+' || *first == '-') {
        ++first;
    }
    double parsed = 0.0;
    const auto [ptr, ec] = std::from_chars(first, last, parsed);
    if (ec != std::errc{} || ptr != last) {
        return Value::of_float(std::numeric_limits<double>::quiet_NaN());
    }
    return Value::of_float(negative ? -parsed : parsed);
}

std::expected<Value, EvalError> number_to_string(std::span<const Value> args) {
    if (args.empty() || args.size() > 2) {
        return arity("numberToString", "a number and an optional radix");
    }
    if (!args[0].is_number()) {
        return type_error("numberToString", "a number");
    }
    std::int32_t radix = 10;
    if (args.size() == 2) {
        if (args[1].as_int() == nullptr) {
            return type_error("numberToString", "an int radix");
        }
        radix = *args[1].as_int();
    }
    if (!valid_radix(radix) || radix == 0) {
        return fail("TESSERA_IR_EVAL_RANGE", "`numberToString` radix must be 2 to 36");
    }
    if (const std::int32_t* integer = args[0].as_int()) {
        if (radix == 10) {
            return Value::of_string(int_text(*integer));
        }
        static constexpr char kDigits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
        const bool negative = *integer < 0;
        std::uint32_t magnitude = negative ? 0U - static_cast<std::uint32_t>(*integer)
                                           : static_cast<std::uint32_t>(*integer);
        std::string out;
        do {
            out.push_back(kDigits[magnitude % static_cast<std::uint32_t>(radix)]);
            magnitude /= static_cast<std::uint32_t>(radix);
        } while (magnitude != 0);
        if (negative) {
            out.push_back('-');
        }
        std::reverse(out.begin(), out.end());
        return Value::of_string(std::move(out));
    }
    if (radix != 10) {
        return fail("TESSERA_IR_EVAL_UNSUPPORTED",
                    "`numberToString` radix other than 10 is only for ints");
    }
    return Value::of_string(float_text(args[0].number()));
}

} // namespace

bool is_number_stdlib_function(std::string_view name) noexcept {
    return name == "numberFrom" || name == "numberParseInt" || name == "numberParseFloat" ||
           name == "numberToString";
}

std::expected<StdlibOutcome, EvalError> call_number_stdlib(std::string_view name,
                                                           std::span<const Value> args) {
    std::expected<Value, EvalError> result =
        fail("TESSERA_IR_EVAL_FUNCTION",
             "`" + std::string(name) + "` is not a number standard-library function");
    if (name == "numberFrom") {
        result = number_from(args);
    } else if (name == "numberParseInt") {
        result = number_parse_int(args);
    } else if (name == "numberParseFloat") {
        result = number_parse_float(args);
    } else if (name == "numberToString") {
        result = number_to_string(args);
    }
    if (!result) {
        return std::unexpected(std::move(result.error()));
    }
    return StdlibOutcome{std::move(*result), 0};
}

} // namespace tessera::compiler::eval::detail
