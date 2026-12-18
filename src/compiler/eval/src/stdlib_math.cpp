// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): Math functions, Math constants and the Number predicates of the
// interpreter standard library. Every result is binary64 (float), locale-independent, and follows
// IEEE-754 for NaN and infinities. `Math.random` is host-seeded and lives in evaluator_stdlib.cpp.

#include "stdlib_internal.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <string_view>

namespace tessera::compiler::eval::detail {
namespace {

std::expected<double, EvalError> one_number(std::string_view name, std::span<const Value> args) {
    if (args.size() != 1) {
        return arity(name, "one number");
    }
    if (!args[0].is_number()) {
        return type_error(name, "a number");
    }
    return args[0].number();
}

std::expected<StdlibOutcome, EvalError> direct(std::span<const Value> args, double result) {
    if (args.size() != 0) {
        return arity("math constant", "no arguments");
    }
    return StdlibOutcome{Value::of_float(result), 0};
}

std::expected<StdlibOutcome, EvalError>
unary_float(std::string_view name, std::span<const Value> args, double (*fn)(double)) {
    auto x = one_number(name, args);
    if (!x) {
        return std::unexpected(std::move(x.error()));
    }
    return StdlibOutcome{Value::of_float(fn(*x)), 0};
}

} // namespace

bool is_math_stdlib_function(std::string_view name) noexcept {
    return name == "mathMax" || name == "mathMin" || name == "mathPow" || name == "mathSqrt" ||
           name == "mathCbrt" || name == "mathExp" || name == "mathExpm1" || name == "mathLog1p" ||
           name == "mathAcosh" || name == "mathAsinh" || name == "mathAtanh" ||
           name == "mathCosh" || name == "mathSinh" || name == "mathTanh" || name == "mathFround" ||
           name == "mathClz32" || name == "mathImul" || name == "mathLog" || name == "mathLog2" ||
           name == "mathLog10" || name == "mathSin" || name == "mathCos" || name == "mathTan" ||
           name == "mathAsin" || name == "mathAcos" || name == "mathAtan" || name == "mathAtan2" ||
           name == "mathHypot" || name == "mathTrunc" || name == "mathSign" || name == "mathPi" ||
           name == "mathE" || name == "mathLn2" || name == "mathLn10" || name == "mathLog2e" ||
           name == "mathLog10e" || name == "mathSqrt1_2" || name == "mathSqrt2" ||
           name == "numberIsFinite" || name == "numberIsNaN" || name == "numberIsInteger" ||
           name == "numberIsSafeInteger" || name == "numberMaxSafeInteger" ||
           name == "numberMinSafeInteger" || name == "numberEpsilon" || name == "numberMaxValue" ||
           name == "numberMinValue" || name == "numberPositiveInfinity" ||
           name == "numberNegativeInfinity" || name == "numberNaN";
}

std::expected<StdlibOutcome, EvalError> call_math_stdlib(std::string_view name,
                                                         std::span<const Value> args) {
    if (name == "mathMax" || name == "mathMin") {
        const bool maximum = name == "mathMax";
        if (args.empty()) {
            return StdlibOutcome{Value::of_float(maximum ? -std::numeric_limits<double>::infinity()
                                                         : std::numeric_limits<double>::infinity()),
                                 0};
        }
        bool all_ints = true;
        bool any_nan = false;
        double best = args[0].number();
        for (const Value& arg : args) {
            if (!arg.is_number()) {
                return type_error(name, "numbers");
            }
            all_ints = all_ints && arg.as_int() != nullptr;
            const double value = arg.number();
            if (std::isnan(value)) {
                any_nan = true;
            } else if (maximum ? value > best : value < best) {
                best = value;
            }
        }
        if (any_nan) {
            return StdlibOutcome{Value::of_float(std::numeric_limits<double>::quiet_NaN()),
                                 args.size()};
        }
        if (all_ints) {
            std::int32_t best_int = *args[0].as_int();
            for (const Value& arg : args) {
                const std::int32_t value = *arg.as_int();
                if (maximum ? value > best_int : value < best_int) {
                    best_int = value;
                }
            }
            return StdlibOutcome{Value::of_int(best_int), args.size()};
        }
        return StdlibOutcome{Value::of_float(best), args.size()};
    }
    if (name == "mathPow" || name == "mathAtan2") {
        if (args.size() != 2) {
            return arity(name, "two numbers");
        }
        if (!args[0].is_number() || !args[1].is_number()) {
            return type_error(name, "two numbers");
        }
        return StdlibOutcome{Value::of_float(name == "mathPow"
                                                 ? std::pow(args[0].number(), args[1].number())
                                                 : std::atan2(args[0].number(), args[1].number())),
                             0};
    }
    if (name == "mathHypot") {
        double sum = 0.0;
        for (const Value& arg : args) {
            if (!arg.is_number()) {
                return type_error(name, "numbers");
            }
            const double value = arg.number();
            if (std::isnan(value)) {
                return StdlibOutcome{Value::of_float(std::numeric_limits<double>::quiet_NaN()), 0};
            }
            if (std::isinf(value)) {
                return StdlibOutcome{Value::of_float(std::numeric_limits<double>::infinity()), 0};
            }
            sum += value * value;
        }
        return StdlibOutcome{Value::of_float(std::sqrt(sum)), args.size()};
    }
    if (name == "mathImul") {
        if (args.size() != 2) {
            return arity(name, "two numbers");
        }
        if (!args[0].is_number() || !args[1].is_number()) {
            return type_error(name, "two numbers");
        }
        const auto to_u32 = [](double value) -> std::uint32_t {
            if (!std::isfinite(value)) {
                return 0;
            }
            const double truncated = std::trunc(value);
            const double wrapped = std::fmod(truncated, 4294967296.0);
            const double positive = wrapped < 0.0 ? wrapped + 4294967296.0 : wrapped;
            return static_cast<std::uint32_t>(positive);
        };
        const std::uint32_t product = to_u32(args[0].number()) * to_u32(args[1].number());
        return StdlibOutcome{Value::of_int(static_cast<std::int32_t>(product)), 0};
    }
    if (name == "mathClz32") {
        if (args.size() != 1) {
            return arity(name, "one number");
        }
        if (!args[0].is_number()) {
            return type_error(name, "a number");
        }
        std::uint32_t bits = 0;
        if (std::isfinite(args[0].number())) {
            const double wrapped = std::fmod(std::trunc(args[0].number()), 4294967296.0);
            bits = static_cast<std::uint32_t>(wrapped < 0.0 ? wrapped + 4294967296.0 : wrapped);
        }
        std::int32_t count = 0;
        if (bits == 0) {
            count = 32;
        } else {
            std::uint32_t mask = 0x80000000U;
            while ((bits & mask) == 0) {
                ++count;
                mask >>= 1U;
            }
        }
        return StdlibOutcome{Value::of_int(count), 0};
    }
    if (name == "mathFround") {
        if (args.size() != 1) {
            return arity(name, "one number");
        }
        if (!args[0].is_number()) {
            return type_error(name, "a number");
        }
        return StdlibOutcome{
            Value::of_float(static_cast<double>(static_cast<float>(args[0].number()))), 0};
    }
    if (name == "mathAcosh") {
        return unary_float(name, args, [](double x) { return std::acosh(x); });
    }
    if (name == "mathAsinh") {
        return unary_float(name, args, [](double x) { return std::asinh(x); });
    }
    if (name == "mathAtanh") {
        return unary_float(name, args, [](double x) { return std::atanh(x); });
    }
    if (name == "mathCosh") {
        return unary_float(name, args, [](double x) { return std::cosh(x); });
    }
    if (name == "mathSinh") {
        return unary_float(name, args, [](double x) { return std::sinh(x); });
    }
    if (name == "mathTanh") {
        return unary_float(name, args, [](double x) { return std::tanh(x); });
    }
    if (name == "mathExpm1") {
        return unary_float(name, args, [](double x) { return std::expm1(x); });
    }
    if (name == "mathLog1p") {
        return unary_float(name, args, [](double x) { return std::log1p(x); });
    }
    if (name == "mathSqrt") {
        return unary_float(name, args, [](double x) { return std::sqrt(x); });
    }
    if (name == "mathCbrt") {
        return unary_float(name, args, [](double x) { return std::cbrt(x); });
    }
    if (name == "mathExp") {
        return unary_float(name, args, [](double x) { return std::exp(x); });
    }
    if (name == "mathLog") {
        return unary_float(name, args, [](double x) { return std::log(x); });
    }
    if (name == "mathLog2") {
        return unary_float(name, args, [](double x) { return std::log2(x); });
    }
    if (name == "mathLog10") {
        return unary_float(name, args, [](double x) { return std::log10(x); });
    }
    if (name == "mathSin") {
        return unary_float(name, args, [](double x) { return std::sin(x); });
    }
    if (name == "mathCos") {
        return unary_float(name, args, [](double x) { return std::cos(x); });
    }
    if (name == "mathTan") {
        return unary_float(name, args, [](double x) { return std::tan(x); });
    }
    if (name == "mathAsin") {
        return unary_float(name, args, [](double x) { return std::asin(x); });
    }
    if (name == "mathAcos") {
        return unary_float(name, args, [](double x) { return std::acos(x); });
    }
    if (name == "mathAtan") {
        return unary_float(name, args, [](double x) { return std::atan(x); });
    }
    if (name == "mathTrunc") {
        return unary_float(name, args, [](double x) { return std::trunc(x); });
    }
    if (name == "mathSign") {
        auto x = one_number(name, args);
        if (!x) {
            return std::unexpected(std::move(x.error()));
        }
        const double value = *x;
        if (std::isnan(value)) {
            return StdlibOutcome{Value::of_float(value), 0};
        }
        if (value == 0.0) {
            return StdlibOutcome{Value::of_float(std::copysign(0.0, value)), 0};
        }
        return StdlibOutcome{Value::of_float(value > 0.0 ? 1.0 : -1.0), 0};
    }
    if (name == "mathPi") {
        return direct(args, std::numbers::pi_v<double>);
    }
    if (name == "mathE") {
        return direct(args, std::numbers::e_v<double>);
    }
    if (name == "mathLn2") {
        return direct(args, std::numbers::ln2_v<double>);
    }
    if (name == "mathLn10") {
        return direct(args, std::numbers::ln10_v<double>);
    }
    if (name == "mathLog2e") {
        return direct(args, std::numbers::log2e_v<double>);
    }
    if (name == "mathLog10e") {
        return direct(args, std::numbers::log10e_v<double>);
    }
    if (name == "mathSqrt1_2") {
        return direct(args, std::numbers::sqrt2_v<double> / 2.0);
    }
    if (name == "mathSqrt2") {
        return direct(args, std::numbers::sqrt2_v<double>);
    }
    if (name == "numberIsFinite" || name == "numberIsNaN" || name == "numberIsInteger" ||
        name == "numberIsSafeInteger") {
        if (args.size() != 1) {
            return arity(name, "one value");
        }
        const Value& value = args[0];
        if (name == "numberIsFinite") {
            const bool finite = value.is_number() && std::isfinite(value.number());
            return StdlibOutcome{Value::of_bool(finite), 0};
        }
        if (name == "numberIsNaN") {
            const bool nan = value.is_number() && std::isnan(value.number());
            return StdlibOutcome{Value::of_bool(nan), 0};
        }
        if (name == "numberIsInteger") {
            if (value.as_int() != nullptr) {
                return StdlibOutcome{Value::of_bool(true), 0};
            }
            const double* number = value.as_float();
            const bool integer =
                number != nullptr && std::isfinite(*number) && std::trunc(*number) == *number;
            return StdlibOutcome{Value::of_bool(integer), 0};
        }
        if (value.as_int() != nullptr) {
            return StdlibOutcome{Value::of_bool(true), 0};
        }
        const double* number = value.as_float();
        const bool safe = number != nullptr && std::isfinite(*number) &&
                          std::trunc(*number) == *number &&
                          std::fabs(*number) <= 9007199254740991.0;
        return StdlibOutcome{Value::of_bool(safe), 0};
    }
    if (name == "numberMaxSafeInteger" || name == "numberMinSafeInteger" ||
        name == "numberEpsilon" || name == "numberMaxValue" || name == "numberMinValue" ||
        name == "numberPositiveInfinity" || name == "numberNegativeInfinity" ||
        name == "numberNaN") {
        if (!args.empty()) {
            return arity(name, "no arguments");
        }
        double value = 0.0;
        if (name == "numberMaxSafeInteger") {
            value = 9007199254740991.0;
        } else if (name == "numberMinSafeInteger") {
            value = -9007199254740991.0;
        } else if (name == "numberEpsilon") {
            value = std::numeric_limits<double>::epsilon();
        } else if (name == "numberMaxValue") {
            value = std::numeric_limits<double>::max();
        } else if (name == "numberMinValue") {
            value = std::numeric_limits<double>::denorm_min();
        } else if (name == "numberPositiveInfinity") {
            value = std::numeric_limits<double>::infinity();
        } else if (name == "numberNegativeInfinity") {
            value = -std::numeric_limits<double>::infinity();
        } else {
            value = std::numeric_limits<double>::quiet_NaN();
        }
        return StdlibOutcome{Value::of_float(value), 0};
    }
    return fail("TESSERA_IR_EVAL_FUNCTION",
                "`" + std::string(name) + "` is not a math standard-library function");
}

} // namespace tessera::compiler::eval::detail
