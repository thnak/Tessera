// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): the pure sequence helper `arraySlice` (split out of
// evaluator_stdlib_collections.cpp at the source-size limit). Strings count code points; lists,
// tuples and JSON arrays share one clamped [start, end) view with negative bounds from the end.

#include "stdlib_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::eval::detail {
namespace {

std::int64_t slice_index(const Value& value) {
    if (const std::int32_t* integer = value.as_int()) {
        return *integer;
    }
    if (const double* number = value.as_float(); number != nullptr && std::isfinite(*number)) {
        if (*number >= static_cast<double>(std::numeric_limits<std::int64_t>::max())) {
            return std::numeric_limits<std::int64_t>::max();
        }
        if (*number <= static_cast<double>(std::numeric_limits<std::int64_t>::min())) {
            return std::numeric_limits<std::int64_t>::min();
        }
        return static_cast<std::int64_t>(std::trunc(*number));
    }
    return std::numeric_limits<std::int64_t>::min();
}

} // namespace

std::expected<Value, EvalError> collection_slice(std::span<const Value> args) {
    if (args.empty() || args.size() > 3) {
        return arity("arraySlice", "a receiver and optional start and end indexes");
    }
    std::int64_t start = 0;
    bool has_end = false;
    std::int64_t end = 0;
    if (args.size() >= 2 && !args[1].is_null()) {
        if (!args[1].is_number()) {
            return type_error("arraySlice", "numeric bounds");
        }
        start = slice_index(args[1]);
    }
    if (args.size() == 3 && !args[2].is_null()) {
        if (!args[2].is_number()) {
            return type_error("arraySlice", "numeric bounds");
        }
        has_end = true;
        end = slice_index(args[2]);
    }
    if (const std::string* text = args[0].as_string()) {
        const auto size = static_cast<std::int64_t>(utf8_length(*text));
        if (start < 0) {
            start = std::max<std::int64_t>(0, size + start);
        }
        start = std::min(start, size);
        if (!has_end) {
            end = size;
        } else if (end < 0) {
            end = std::max<std::int64_t>(0, size + end);
        }
        end = std::clamp<std::int64_t>(end, 0, size);
        if (end <= start) {
            return Value::of_string(std::string());
        }
        const auto first = utf8_span(*text, static_cast<std::size_t>(start));
        const auto last = utf8_span(*text, static_cast<std::size_t>(end));
        if (!first || !last) {
            return Value::of_string(std::string());
        }
        return Value::of_string(text->substr(first->first, last->first - first->first));
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error("arraySlice", "a list or string");
    }
    const auto size = static_cast<std::int64_t>(items->size());
    if (start < 0) {
        start = std::max<std::int64_t>(0, size + start);
    }
    start = std::min(start, size);
    if (!has_end) {
        end = size;
    } else if (end < 0) {
        end = std::max<std::int64_t>(0, size + end);
    }
    end = std::clamp<std::int64_t>(end, 0, size);
    if (end <= start) {
        return Value::of_list({});
    }
    return Value::of_list(List(items->begin() + start, items->begin() + end));
}

} // namespace tessera::compiler::eval::detail
