// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): String methods of the interpreter standard library. String indexes
// count Unicode code points, matching `length`; all searches are byte-wise and locale-independent.

#include "stdlib_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::eval::detail {
namespace {

std::string trim_side(std::string_view text, bool start) {
    const auto space = [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
    };
    std::size_t begin = 0;
    std::size_t end = text.size();
    if (start) {
        while (begin < end && space(text[begin])) {
            ++begin;
        }
    } else {
        while (end > begin && space(text[end - 1])) {
            --end;
        }
    }
    return std::string(text.substr(begin, end - begin));
}

std::string code_point_slice(std::string_view text, std::int64_t start, std::int64_t end) {
    const auto size = static_cast<std::int64_t>(utf8_length(text));
    start = std::clamp<std::int64_t>(start, 0, size);
    end = std::clamp<std::int64_t>(end, 0, size);
    if (end <= start) {
        return {};
    }
    const auto first = utf8_span(text, static_cast<std::size_t>(start));
    const auto last = utf8_span(text, static_cast<std::size_t>(end));
    if (!first || !last) {
        return {};
    }
    return std::string(text.substr(first->first, last->first - first->first));
}

std::int64_t index_value(const Value& value) {
    if (const std::int32_t* integer = value.as_int()) {
        return *integer;
    }
    if (const double* number = value.as_float(); number != nullptr && std::isfinite(*number)) {
        return static_cast<std::int64_t>(std::trunc(*number));
    }
    return std::numeric_limits<std::int64_t>::min();
}

std::expected<Value, EvalError> string_pad(std::string_view name, std::span<const Value> args,
                                           bool start, std::size_t max_bytes) {
    if (args.size() < 2 || args.size() > 3) {
        return arity(name, "a string, a target length and an optional pad string");
    }
    const std::string* text = args[0].as_string();
    if (text == nullptr || !args[1].is_number()) {
        return type_error(name, "a string and a numeric length");
    }
    const std::int64_t target = index_value(args[1]);
    std::string_view pad = " ";
    if (args.size() == 3) {
        if (args[2].as_string() == nullptr) {
            return type_error(name, "a string pad");
        }
        pad = *args[2].as_string();
    }
    const auto length = static_cast<std::int64_t>(utf8_length(*text));
    if (target <= length || pad.empty()) {
        return Value::of_string(*text);
    }
    const auto needed = static_cast<std::size_t>(target - length);
    const std::size_t pad_len = utf8_length(pad);
    if (max_bytes != 0 && static_cast<std::size_t>(target) + 16 > max_bytes) {
        return byte_budget(name);
    }
    std::string padding;
    padding.reserve((needed / std::max<std::size_t>(pad_len, 1) + 1) * pad.size());
    std::size_t added = 0;
    while (added < needed) {
        const auto span = utf8_span(pad, added % pad_len);
        if (!span) {
            break;
        }
        padding.append(pad.substr(span->first, span->second));
        ++added;
    }
    if (auto fits = check_size(name, padding.size() + text->size() + 16, max_bytes); !fits) {
        return std::unexpected(std::move(fits.error()));
    }
    return Value::of_string(start ? padding + *text : *text + padding);
}

std::expected<Value, EvalError> string_repeat(std::span<const Value> args, std::size_t max_bytes) {
    if (args.size() != 2) {
        return arity("stringRepeat", "a string and an int count");
    }
    const std::string* text = args[0].as_string();
    if (text == nullptr || !args[1].is_number()) {
        return type_error("stringRepeat", "a string and a numeric count");
    }
    const std::int64_t count = index_value(args[1]);
    if (count < 0) {
        return fail("TESSERA_IR_EVAL_RANGE", "`stringRepeat` count is negative");
    }
    if (count == 0 || text->empty()) {
        return Value::of_string(std::string());
    }
    if (max_bytes != 0 &&
        static_cast<std::size_t>(count) >
            (max_bytes > 16 ? max_bytes - 16 : 0) / std::max<std::size_t>(text->size(), 1)) {
        return byte_budget("stringRepeat");
    }
    std::string out;
    out.reserve(text->size() * static_cast<std::size_t>(count));
    for (std::int64_t i = 0; i < count; ++i) {
        out.append(*text);
    }
    return Value::of_string(std::move(out));
}

std::expected<Value, EvalError> string_split(std::span<const Value> args) {
    if (args.empty() || args.size() > 3) {
        return arity("stringSplit", "a string, an optional separator and an optional limit");
    }
    const std::string* text = args[0].as_string();
    if (text == nullptr) {
        return type_error("stringSplit", "a string");
    }
    std::int64_t limit = -1;
    if (args.size() == 3) {
        if (!args[2].is_number()) {
            return type_error("stringSplit", "a numeric limit");
        }
        limit = index_value(args[2]);
    }
    List parts;
    if (limit == 0) {
        return Value::of_list(std::move(parts));
    }
    if (args.size() == 1 || args[1].is_null()) {
        parts.push_back(Value::of_string(*text));
        return Value::of_list(std::move(parts));
    }
    const std::string* separator = args[1].as_string();
    if (separator == nullptr) {
        return type_error("stringSplit", "a string separator");
    }
    if (separator->empty()) {
        const std::size_t size = utf8_length(*text);
        for (std::size_t i = 0; i < size; ++i) {
            if (limit >= 0 && static_cast<std::int64_t>(parts.size()) >= limit) {
                break;
            }
            const auto span = utf8_span(*text, i);
            if (!span) {
                break;
            }
            parts.push_back(Value::of_string(text->substr(span->first, span->second)));
        }
        return Value::of_list(std::move(parts));
    }
    std::size_t start = 0;
    while (limit < 0 || static_cast<std::int64_t>(parts.size()) < limit) {
        const std::size_t found = text->find(*separator, start);
        if (found == std::string::npos) {
            parts.push_back(Value::of_string(text->substr(start)));
            break;
        }
        parts.push_back(Value::of_string(text->substr(start, found - start)));
        start = found + separator->size();
    }
    return Value::of_list(std::move(parts));
}

std::expected<Value, EvalError> string_replace(std::span<const Value> args, bool all) {
    const char* name = all ? "stringReplaceAll" : "stringReplace";
    if (args.size() != 3) {
        return arity(name, "a string, a search and a replacement");
    }
    const std::string* text = args[0].as_string();
    const std::string* search = args[1].as_string();
    const std::string* replacement = args[2].as_string();
    if (text == nullptr || search == nullptr || replacement == nullptr) {
        return type_error(name, "three strings");
    }
    if (search->empty()) {
        if (!all) {
            return Value::of_string(*replacement + *text);
        }
        std::string out;
        const std::size_t size = utf8_length(*text);
        for (std::size_t i = 0; i < size; ++i) {
            const auto span = utf8_span(*text, i);
            if (!span) {
                break;
            }
            out.append(*replacement);
            out.append(text->substr(span->first, span->second));
        }
        out.append(*replacement);
        return Value::of_string(std::move(out));
    }
    std::string out;
    std::size_t start = 0;
    while (true) {
        const std::size_t found = text->find(*search, start);
        if (found == std::string::npos) {
            out.append(text->substr(start));
            break;
        }
        out.append(text->substr(start, found - start));
        out.append(*replacement);
        start = found + search->size();
        if (!all) {
            out.append(text->substr(start));
            break;
        }
    }
    return Value::of_string(std::move(out));
}

} // namespace

bool is_string_stdlib_function(std::string_view name) noexcept {
    return name == "stringCharAt" || name == "stringCharCodeAt" || name == "stringFromCharCode" ||
           name == "stringPadStart" || name == "stringPadEnd" || name == "stringRepeat" ||
           name == "stringSubstring" || name == "stringTrimStart" || name == "stringTrimEnd" ||
           name == "stringSplit" || name == "stringReplace" || name == "stringReplaceAll" ||
           name == "stringFrom";
}

std::expected<StdlibOutcome, EvalError>
call_string_stdlib(std::string_view name, std::span<const Value> args, std::size_t max_bytes) {
    if (name == "stringCharAt") {
        if (args.size() != 2) {
            return arity(name, "a string and an int index");
        }
        if (args[0].as_string() == nullptr || !args[1].is_number()) {
            return type_error(name, "a string and a numeric index");
        }
        const std::string& text = *args[0].as_string();
        const std::int64_t raw = index_value(args[1]);
        if (raw < 0) {
            return StdlibOutcome{Value::of_string(std::string()), 0};
        }
        const auto span = utf8_span(text, static_cast<std::size_t>(raw));
        return StdlibOutcome{
            Value::of_string(span ? text.substr(span->first, span->second) : std::string()), 0};
    }
    if (name == "stringCharCodeAt") {
        if (args.size() != 2) {
            return arity(name, "a string and an int index");
        }
        if (args[0].as_string() == nullptr || !args[1].is_number()) {
            return type_error(name, "a string and a numeric index");
        }
        const std::string& text = *args[0].as_string();
        const std::int64_t raw = index_value(args[1]);
        if (raw < 0) {
            return StdlibOutcome{Value::of_float(std::numeric_limits<double>::quiet_NaN()), 0};
        }
        const auto span = utf8_span(text, static_cast<std::size_t>(raw));
        if (!span || span->second == 0) {
            return StdlibOutcome{Value::of_float(std::numeric_limits<double>::quiet_NaN()), 0};
        }
        return StdlibOutcome{Value::of_int(static_cast<std::int32_t>(
                                 utf8_decode_unit(text.substr(span->first, span->second)))),
                             0};
    }
    if (name == "stringFromCharCode") {
        if (args.size() < 1) {
            return arity(name, "one or more code points");
        }
        std::string out;
        for (const Value& arg : args) {
            if (!arg.is_number()) {
                return type_error(name, "int code points");
            }
            const auto code = static_cast<std::uint32_t>(index_value(arg)) & 0x10FFFFU;
            out.append(utf8_encode(code));
        }
        if (auto fits = check_size(name, out.size() + 16, max_bytes); !fits) {
            return std::unexpected(std::move(fits.error()));
        }
        return StdlibOutcome{Value::of_string(std::move(out)), args.size()};
    }
    if (name == "stringPadStart" || name == "stringPadEnd") {
        auto padded = string_pad(name, args, name == "stringPadStart", max_bytes);
        if (!padded) {
            return std::unexpected(std::move(padded.error()));
        }
        return StdlibOutcome{std::move(*padded), 0};
    }
    if (name == "stringRepeat") {
        auto repeated = string_repeat(args, max_bytes);
        if (!repeated) {
            return std::unexpected(std::move(repeated.error()));
        }
        const std::int64_t count = args.size() == 2 && args[1].is_number()
                                       ? std::max<std::int64_t>(index_value(args[1]), 0)
                                       : 0;
        return StdlibOutcome{std::move(*repeated), static_cast<std::size_t>(count)};
    }
    if (name == "stringSubstring") {
        if (args.size() < 2 || args.size() > 3) {
            return arity(name, "a string and one or two int bounds");
        }
        if (args[0].as_string() == nullptr || !args[1].is_number() ||
            (args.size() == 3 && !args[2].is_number())) {
            return type_error(name, "a string and numeric bounds");
        }
        const std::string& text = *args[0].as_string();
        const std::int64_t size = static_cast<std::int64_t>(utf8_length(text));
        std::int64_t start = std::clamp<std::int64_t>(index_value(args[1]), 0, size);
        std::int64_t end = size;
        if (args.size() == 3) {
            end = std::clamp<std::int64_t>(index_value(args[2]), 0, size);
        }
        if (start > end) {
            std::swap(start, end);
        }
        return StdlibOutcome{Value::of_string(code_point_slice(text, start, end)), 0};
    }
    if (name == "stringTrimStart" || name == "stringTrimEnd") {
        if (args.size() != 1) {
            return arity(name, "one string");
        }
        if (args[0].as_string() == nullptr) {
            return type_error(name, "a string");
        }
        return StdlibOutcome{
            Value::of_string(trim_side(*args[0].as_string(), name == "stringTrimStart")), 0};
    }
    if (name == "stringSplit") {
        auto result = string_split(args);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result), 0};
    }
    if (name == "stringReplace" || name == "stringReplaceAll") {
        auto result = string_replace(args, name == "stringReplaceAll");
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result), 0};
    }
    if (name == "stringFrom") {
        if (args.size() > 1) {
            return arity(name, "zero or one value");
        }
        if (args.empty()) {
            return StdlibOutcome{Value::of_string(std::string()), 0};
        }
        auto result = string_from_value(args[0]);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{Value::of_string(std::move(*result)), 0};
    }
    return fail("TESSERA_IR_EVAL_FUNCTION",
                "`" + std::string(name) + "` is not a string standard-library function");
}

} // namespace tessera::compiler::eval::detail
