// SPDX-License-Identifier: MIT

// The explicit numeric conversions of docs/specs/ir-v1-expr.md section 4.2 (#1887 slice 5a).

#include "operators.hpp"
#include "tessera/compiler/eval/number_text.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

namespace tessera::compiler::eval::detail {

bool is_numeric_conversion(std::string_view name) {
    return ir::is_numeric_type(name);
}

// Issue #1887 slice 5a: the explicit conversion `int8_t(x)`, `double(x)` ... (ir-v1-expr.md 4.2).
//
// The evaluator's numbers are an `int32_t` or a `double`, so only a target that one of the two can
// hold exactly is evaluated. The wide targets (`uint32_t`, `int64_t`, `uint64_t`) report
// TESSERA_IR_EVAL_UNREPRESENTABLE for every operand: their arithmetic differs from `int`'s (an
// `int64_t` sum does not wrap at 2^32), so answering with an `int` would silently diverge from the
// generated C++ later in the same expression.
//
// An integer operand converts modulo 2^N (defined in C++20). A floating operand truncates toward
// zero; NaN and a value whose truncation leaves the target's range are undefined in C++, so the
// evaluator reports TESSERA_IR_EVAL_CONVERSION rather than choose a result (no saturation: a
// saturating answer would differ from some C++ implementations). `float(x)` rounds to binary32
// like a `float` store does; `double(x)` is the identity.
std::expected<Value, EvalError> numeric_conversion(std::string_view name,
                                                   std::span<const Value> args) {
    const std::optional<ir::NumericType> found = ir::find_numeric_type(name);
    if (!found) {
        return fail("TESSERA_IR_EVAL_FUNCTION",
                    "`" + std::string(name) + "` is not an allowlisted function");
    }
    const ir::NumericType& target = *found;
    if (args.size() != 1) {
        return fail("TESSERA_IR_EVAL_ARITY",
                    "`" + std::string(target.name) + "` takes 1 argument(s)");
    }
    if (!args[0].is_number()) {
        return fail("TESSERA_IR_EVAL_TYPE", "`" + std::string(target.name) + "` needs a number");
    }
    if (target.kind == ir::NumericKind::Floating) {
        const double number = args[0].number();
        return Value::of_float(target.bits == 32 ? static_cast<double>(static_cast<float>(number))
                                                 : number);
    }
    if (target.bits > 32 || (target.kind == ir::NumericKind::Unsigned && target.bits == 32)) {
        return fail("TESSERA_IR_EVAL_UNREPRESENTABLE",
                    "`" + std::string(target.name) +
                        "` has no evaluator value: the evaluator holds an int32_t or a double");
    }
    const bool is_signed = target.kind == ir::NumericKind::Signed;
    const std::int64_t low = is_signed ? -(std::int64_t{1} << (target.bits - 1)) : 0;
    const std::int64_t high = is_signed ? (std::int64_t{1} << (target.bits - 1)) - 1
                                        : (std::int64_t{1} << target.bits) - 1;
    if (const std::int32_t* integer = args[0].as_int()) {
        if (*integer >= low && *integer <= high) {
            return Value::of_int(*integer);
        }
        // Wrap modulo 2^bits, then move a signed result back into its range.
        const std::int64_t modulus = std::int64_t{1} << target.bits;
        std::int64_t wrapped = ((std::int64_t{*integer} % modulus) + modulus) % modulus;
        if (is_signed && wrapped > high) {
            wrapped -= modulus;
        }
        return Value::of_int(static_cast<std::int32_t>(wrapped));
    }
    const double truncated = std::trunc(args[0].number());
    // Compare as doubles: `low` and `high` are at most 2^32 - 1, exact in a double.
    if (std::isnan(truncated) || truncated < static_cast<double>(low) ||
        truncated > static_cast<double>(high)) {
        return fail("TESSERA_IR_EVAL_CONVERSION",
                    "`" + std::string(target.name) + "(" + float_text(args[0].number()) +
                        ")` is outside the range of " + std::string(target.name) +
                        "; the C++ conversion is undefined");
    }
    return Value::of_int(static_cast<std::int32_t>(truncated));
}

} // namespace tessera::compiler::eval::detail
