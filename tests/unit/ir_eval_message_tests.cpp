// SPDX-License-Identifier: MIT
//
// The IR evaluator's text forms (docs/specs/ir-v1.md section 4.2): number text (`int_text`,
// `float_text`, `fixed_text`) and the message read with and without a resolver. Split out of
// ir_eval_tests.cpp (source-size limit).

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/eval/number_text.hpp"
#include "tessera/compiler/ir/expr.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace eval = tessera::compiler::eval;

constexpr std::int32_t kIntMin = std::numeric_limits<std::int32_t>::min();
const double kNan = std::numeric_limits<double>::quiet_NaN();
const double kInf = std::numeric_limits<double>::infinity();

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "ir_eval_message: " << message << "\n";
    }
    return condition;
}

ir::ExprPtr lit(int value) {
    return ir::make_literal(std::int64_t{value});
}

bool number_text() {
    bool ok = expect(eval::int_text(0) == "0" && eval::int_text(-42) == "-42" &&
                         eval::int_text(kIntMin) == "-2147483648",
                     "int text is base 10");
    ok = expect(eval::float_text(1.0) == "1" && eval::float_text(0.5) == "0.5" &&
                    eval::float_text(0.1) == "0.1" && eval::float_text(100.0) == "100",
                "float text is the shortest round-trip form") &&
         ok;
    ok = expect(eval::float_text(-0.0) == "-0", "negative zero prints as -0") && ok;
    ok = expect(eval::float_text(kNan) == "NaN" && eval::float_text(kInf) == "Infinity" &&
                    eval::float_text(-kInf) == "-Infinity",
                "NaN and the infinities have fixed names") &&
         ok;
    ok = expect(eval::float_text(1e21) == "1e+21", "large values use the shortest form") && ok;

    // formatNumber: fixed, correctly rounded from the exact value, ties away from zero.
    ok = expect(eval::fixed_text(2.5, 0) == "3", "2.5 with 0 decimals rounds away") && ok;
    ok = expect(eval::fixed_text(-2.5, 0) == "-3", "-2.5 with 0 decimals rounds away") && ok;
    ok = expect(eval::fixed_text(0.5, 0) == "1", "0.5 rounds to 1") && ok;
    ok =
        expect(eval::fixed_text(0.125, 2) == "0.13", "0.125 is an exact tie and rounds away") && ok;
    // 1.005 is below the tie in binary (1.00499999999999989...), so it rounds down.
    ok = expect(eval::fixed_text(1.005, 2) == "1.00", "1.005 rounds from its exact value") && ok;
    ok = expect(eval::fixed_text(1.0, 3) == "1.000", "trailing zeros are kept") && ok;
    ok = expect(eval::fixed_text(9.999, 2) == "10.00", "a carry grows the integer part") && ok;
    ok = expect(eval::fixed_text(0.0, 2) == "0.00", "zero") && ok;
    ok = expect(eval::fixed_text(1234567.891, 1) == "1234567.9", "no thousands separator") && ok;
    ok = expect(eval::fixed_text(3.14159, 25) == eval::fixed_text(3.14159, 20),
                "decimals clamp to 20") &&
         ok;
    ok = expect(eval::fixed_text(3.14159, -3) == "3", "negative decimals clamp to 0") && ok;
    ok = expect(eval::fixed_text(kNan, 2) == "NaN" && eval::fixed_text(-kInf, 2) == "-Infinity",
                "NaN and Infinity in fixed form") &&
         ok;
    ok = expect(eval::fixed_text(-0.001, 2) == "-0.00",
                "a negative that rounds to zero keeps its sign") &&
         ok;
    ok = expect(eval::fixed_text(1e22, 0) == "10000000000000000000000", "large values are exact") &&
         ok;
    return ok;
}
bool message_read_shows_the_key_or_the_resolver() {
    // No catalog: the read is the visible message id, as the runtime shows a missing key.
    eval::Evaluator plain;
    const auto key = plain.evaluate(*ir::make_message("orders.count", {}), {});
    bool ok = expect(key.has_value() && key->as_string() != nullptr &&
                         *key->as_string() == "orders.count",
                     "a message with no resolver is its id");
    // A resolver (the preview's default-locale catalog) gets the id and the evaluated arguments.
    std::vector<ir::RecordField> arguments;
    arguments.push_back(ir::RecordField{"count", lit(3)});
    const auto message = ir::make_message("orders.count", std::move(arguments));
    eval::Evaluator evaluator;
    evaluator.set_message_resolver(
        [](void*, const std::string& id,
           const std::vector<eval::MessageArg>& args) -> std::optional<std::string> {
            if (id != "orders.count" || args.size() != 1 || args[0].name != "count" ||
                args[0].value.as_int() == nullptr) {
                return std::nullopt;
            }
            return "You have " + std::to_string(*args[0].value.as_int()) + " orders";
        },
        nullptr);
    const auto text = evaluator.evaluate(*message, {});
    ok = expect(text.has_value() && text->as_string() != nullptr &&
                    *text->as_string() == "You have 3 orders",
                "the resolver formats the pattern") &&
         ok;
    const auto unknown = evaluator.evaluate(*ir::make_message("other.key", {}), {});
    return expect(unknown.has_value() && unknown->as_string() != nullptr &&
                      *unknown->as_string() == "other.key",
                  "an id the resolver does not know falls back to the id") &&
           ok;
}

} // namespace

int main() {
    bool ok = number_text();
    ok = message_read_shows_the_key_or_the_resolver() && ok;
    if (!ok) {
        return 1;
    }
    std::cout << "ir_eval_message: ok\n";
    return 0;
}
