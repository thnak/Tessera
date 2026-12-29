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

// Recursive value size in bytes, stopping once `limit` is passed (evaluator_budget.cpp); the
// standard library uses it to refuse oversized results before building them.
[[nodiscard]] std::size_t value_bytes(const Value& value, std::size_t limit);

// ADR-140 section 3.3 (#1798): length and membership of a tuple or JSON array/string (used by the
// common `length`/`includes` builtins; nullopt when the receiver is none of those).
[[nodiscard]] std::optional<std::int32_t> generic_length(const Value& value);
[[nodiscard]] std::optional<bool> generic_includes(const Value& container, const Value& item);

// Equality used by `includes`/`indexOf` and the standard library: numbers by value (so 0.0 and
// -0.0 match), a JSON primitive against the equivalent plain value, else structural identity.
[[nodiscard]] bool values_equal(const Value& a, const Value& b);

// The total order of `list.sort` and `compare` (issue #1625): numbers by value with NaN last,
// strings byte-wise (locale-independent), bool false < true. Null when the two values are not
// orderable together.
[[nodiscard]] std::optional<int> compare_order(const Value& left, const Value& right);

// The allowlisted pure functions of ir-v1 section 4.2.
[[nodiscard]] std::expected<Value, EvalError> call_function(std::string_view name,
                                                            std::span<const Value> args);

// ADR-140 section 3.3 (#1798): a pure interpreter standard-library call and how many budget steps
// beyond the call itself it charges (element operations charge per element). `max_bytes` is the
// evaluator's value-byte cap (0 = unlimited), checked before a large result is built.
struct StdlibOutcome {
    Value value;
    std::size_t extra_steps = 0;
};
// True for every interpreter standard-library call name (pure, callback-taking or host-seeded).
[[nodiscard]] bool is_stdlib_function(std::string_view name) noexcept;
// Nullopt when `name` is not a pure standard-library function (host/callback ones are handled by
// `Evaluator::eval_stdlib_call`); an error when the call is malformed or over the byte cap.
[[nodiscard]] std::expected<std::optional<StdlibOutcome>, EvalError>
call_stdlib_pure(std::string_view name, std::span<const Value> args, std::size_t max_bytes);

// ADR-140 section 3.3 (#1798): `String(x)`/template-style text of a value, and the JSON helpers
// (`std::expected` with TESSERA_IR_EVAL_JSON / TESSERA_IR_EVAL_BUDGET).
[[nodiscard]] std::expected<std::string, EvalError> string_from_value(const Value& value);
[[nodiscard]] std::expected<Value, EvalError>
json_parse_text(std::string_view text, std::size_t max_bytes, std::size_t& steps);
[[nodiscard]] std::expected<std::string, EvalError>
json_stringify_value(const Value& value, int indent, std::string_view gap, std::size_t max_bytes,
                     std::size_t& steps);

// ADR-111 item 4: `map<string,V>` operations (builtins_map.cpp). Nullopt when `name` is not a map
// function, so `call_function` keeps its one dispatch.
[[nodiscard]] std::optional<std::expected<Value, EvalError>>
call_map_function(std::string_view name, std::span<const Value> args);

// The `tessera::ui` backed functions (builtins_ui.cpp); empty for any other name.
[[nodiscard]] std::optional<std::expected<Value, EvalError>>
call_ui_function(std::string_view name, std::span<const Value> args);

// Issue #1887 slice 5a: `int8_t(x)`, `double(x)` ... the explicit numeric conversions, named after
// the target type (builtins_numeric.cpp). `call_function` forwards a numeric type name to it.
[[nodiscard]] bool is_numeric_conversion(std::string_view name);
[[nodiscard]] std::expected<Value, EvalError> numeric_conversion(std::string_view name,
                                                                 std::span<const Value> args);

// The text a template substitutes for a value (ir-v1 section 4.1); only strings and numbers have
// one.
[[nodiscard]] std::expected<std::string, EvalError> template_text(const Value& value);

} // namespace tessera::compiler::eval::detail
