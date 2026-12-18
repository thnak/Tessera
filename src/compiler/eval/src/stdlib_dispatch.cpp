// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): the interpreter standard-library dispatch. Pure calls are answered
// here; callback-taking (`Array.prototype.map` ...), `Math.random` and the host-seamed `Date` /
// `Intl` calls are answered by `Evaluator::eval_stdlib_call` (evaluator_stdlib*.cpp).

#include "stdlib_internal.hpp"

#include <algorithm>
#include <limits>
#include <string_view>
#include <utility>

namespace tessera::compiler::eval::detail {
namespace {

std::int32_t code_points(const std::string& text) {
    std::int64_t count = 0;
    for (const char c : text) {
        count += (static_cast<unsigned char>(c) & 0xC0U) != 0x80U ? 1 : 0;
    }
    return static_cast<std::int32_t>(
        std::min<std::int64_t>(count, std::numeric_limits<std::int32_t>::max()));
}

} // namespace

std::optional<std::int32_t> generic_length(const Value& value) {
    constexpr std::int32_t kMax = std::numeric_limits<std::int32_t>::max();
    if (const JsonValue* json = value.as_json()) {
        if (json->kind == JsonValue::Kind::Array) {
            return static_cast<std::int32_t>(
                std::min<std::size_t>(json->items.size(), static_cast<std::size_t>(kMax)));
        }
        if (json->kind == JsonValue::Kind::String) {
            return code_points(json->text);
        }
    }
    if (const TupleValue* tuple = value.as_tuple()) {
        return static_cast<std::int32_t>(
            std::min<std::size_t>(tuple->elements.size(), static_cast<std::size_t>(kMax)));
    }
    return std::nullopt;
}

std::optional<bool> generic_includes(const Value& container, const Value& item) {
    const auto any_equal = [&item](const auto& items) {
        for (const Value& element : items) {
            if (values_equal(element, item)) {
                return true;
            }
        }
        return false;
    };
    if (const List* list = container.as_list()) {
        return any_equal(*list);
    }
    if (const TupleValue* tuple = container.as_tuple()) {
        return any_equal(tuple->elements);
    }
    if (const JsonValue* json = container.as_json();
        json != nullptr && json->kind == JsonValue::Kind::Array) {
        return any_equal(json->items);
    }
    return std::nullopt;
}

bool is_stdlib_function(std::string_view name) noexcept {
    return is_array_stdlib_function(name) || is_string_stdlib_function(name) ||
           is_number_stdlib_function(name) || is_math_stdlib_function(name) ||
           is_object_stdlib_function(name) || is_json_stdlib_function(name) ||
           // Callback-taking array methods (evaluator_stdlib_collections.cpp).
           name == "arrayMap" || name == "arrayFilter" || name == "arrayFind" ||
           name == "arrayFindIndex" || name == "arrayFindLast" || name == "arrayFindLastIndex" ||
           name == "arraySome" || name == "arrayEvery" || name == "arrayForEach" ||
           name == "arrayReduce" || name == "arrayReduceRight" || name == "arrayFlatMap" ||
           name == "arraySort" || name == "arraySlice" || name == "arrayFrom" ||
           // Host-seeded and host-formatted calls (evaluator_stdlib.cpp).
           name == "mathRandom" || name == "dateNow" || name == "dateFromMillis" ||
           name == "dateFromString" || name == "dateFromFields" || name == "dateUtc" ||
           name == "dateParse" || name == "dateGetTime" || name == "dateGetUTCFullYear" ||
           name == "dateGetUTCMonth" || name == "dateGetUTCDate" || name == "dateGetUTCDay" ||
           name == "dateGetUTCHours" || name == "dateGetUTCMinutes" ||
           name == "dateGetUTCSeconds" || name == "dateGetUTCMilliseconds" ||
           name == "dateToISOString" || name == "dateToJSON" || name == "dateGetTimezoneOffset" ||
           name == "intlFormatNumber" || name == "intlFormatDate";
}

std::expected<std::optional<StdlibOutcome>, EvalError>
call_stdlib_pure(std::string_view name, std::span<const Value> args, std::size_t max_bytes) {
    if (is_array_stdlib_function(name)) {
        auto result = call_array_stdlib(name, args, max_bytes);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return std::optional<StdlibOutcome>(std::move(*result));
    }
    if (is_string_stdlib_function(name)) {
        auto result = call_string_stdlib(name, args, max_bytes);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return std::optional<StdlibOutcome>(std::move(*result));
    }
    if (is_number_stdlib_function(name)) {
        auto result = call_number_stdlib(name, args);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return std::optional<StdlibOutcome>(std::move(*result));
    }
    if (is_math_stdlib_function(name)) {
        auto result = call_math_stdlib(name, args);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return std::optional<StdlibOutcome>(std::move(*result));
    }
    if (is_object_stdlib_function(name)) {
        auto result = call_object_stdlib(name, args, max_bytes);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return std::optional<StdlibOutcome>(std::move(*result));
    }
    if (is_json_stdlib_function(name)) {
        auto result = call_json_stdlib(name, args, max_bytes);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return std::optional<StdlibOutcome>(std::move(*result));
    }
    return std::optional<StdlibOutcome>(std::nullopt);
}

} // namespace tessera::compiler::eval::detail
