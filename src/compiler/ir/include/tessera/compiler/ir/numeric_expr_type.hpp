// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/expr.hpp"

#include <functional>
#include <string>

namespace tessera::compiler::ir {

// A small, conservative type inference over the numeric part of an IR expression (#1887 slice 5).
// There is no full expression typing in the IR; this answers one question: "which numeric type does
// C++ give this expression?". It applies the usual arithmetic conversions on the table of
// numeric_types.hpp (`int` and `int32_t` are the same 32 bit signed type and are both named `int`
// when they are a result).
//
// `ref_type(expr)` returns the declared IR type of a `Ref` or `ListIndex` node, or "" when it is
// not known. It is the only source of types besides literals, so an operand it cannot type makes
// the whole expression "" (unknown). A caller must never warn about an unknown type.
//
// The result is a numeric type name of the table, `"bool"` (a comparison, `&&`, `||`, `!`, a bool
// ref or literal), or "" for unknown or not numeric (a string, a list, a record, a call it does not
// know). Rules:
//  * an integer literal is `int` (`int64_t` when it does not fit), a fractional literal is
//  `double`;
//  * `int8_t`, `int16_t`, `uint8_t`, `uint16_t` and `bool` promote to `int` in arithmetic;
//  * a floating operand wins (`double` over `float` over any integer);
//  * integers: same signedness gives the wider; mixed signedness gives the unsigned one when its
//    width is at least the signed one's, otherwise the signed one;
//  * `min`/`max`/`clamp`/`abs` give the common type of their operands; `floor`/`ceil`/`round`/
//    `toInt`/`length`/`parseIntOr` give `int`; `toFloat`/`parseFloatOr` give `double`; a call named
//    after a numeric type with one operand gives that type.
[[nodiscard]] std::string
numeric_expr_type(const Expr& expr, const std::function<std::string(const Expr&)>& ref_type);

// As above, but a fractional literal adapts to a floating operand it meets (`f * 0.5` is `float`
// for a `float` `f`, the way the TypeScript author reads it), and an expression made only of
// literals is "" (its type is whatever the target wants; a range check owns that case). Used by the
// narrowing warning, so a literal alone never makes `double -> float`.
[[nodiscard]] std::string
numeric_expr_type_lenient(const Expr& expr,
                          const std::function<std::string(const Expr&)>& ref_type);

// The usual arithmetic conversions of two numeric type names; "" when either is not numeric (or
// bool). Exposed so a caller that already has the operand types needs no expression.
[[nodiscard]] std::string common_numeric_type(const std::string& left, const std::string& right);

} // namespace tessera::compiler::ir
