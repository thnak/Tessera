// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/eval/evaluator.hpp"

#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace tessera::compiler::eval::detail {

[[nodiscard]] std::unexpected<EvalError> fail(std::string code, std::string message);

// `+ - * / % == != < <= > >=` on two evaluated operands. `&&` and `||` short-circuit, so the
// evaluator handles them. `modulo_zero` is set when an `int % 0` produced the defined result 0.
[[nodiscard]] std::expected<Value, EvalError> apply_binary(std::string_view op, const Value& left,
                                                           const Value& right, bool& modulo_zero);

// `!`, `-` and `+`.
[[nodiscard]] std::expected<Value, EvalError> apply_unary(std::string_view op, const Value& value);

// The total order of `list.sort` and `compare` (issue #1625): numbers by value with NaN last,
// strings byte-wise (locale-independent), bool false < true. Null when the two values are not
// orderable together.
[[nodiscard]] std::optional<int> compare_order(const Value& left, const Value& right);

// The allowlisted pure functions of ir-v1 section 4.2.
[[nodiscard]] std::expected<Value, EvalError> call_function(std::string_view name,
                                                            std::span<const Value> args);

// ADR-111 item 4: `map<string,V>` operations (builtins_map.cpp). Nullopt when `name` is not a map
// function, so `call_function` keeps its one dispatch.
[[nodiscard]] std::optional<std::expected<Value, EvalError>>
call_map_function(std::string_view name, std::span<const Value> args);

// Issue #1887 slice 5a: `int8_t(x)`, `double(x)` ... the explicit numeric conversions, named after
// the target type (builtins_numeric.cpp). `call_function` forwards a numeric type name to it.
[[nodiscard]] bool is_numeric_conversion(std::string_view name);
[[nodiscard]] std::expected<Value, EvalError> numeric_conversion(std::string_view name,
                                                                 std::span<const Value> args);

// The text a template substitutes for a value (ir-v1 section 4.1); only strings and numbers have
// one.
[[nodiscard]] std::expected<std::string, EvalError> template_text(const Value& value);

} // namespace tessera::compiler::eval::detail
