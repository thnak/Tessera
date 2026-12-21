// SPDX-License-Identifier: MIT
//
// ADR-140 section 3.3 (#1798): table-like evaluator cases for the interpreter standard library —
// Array, String, Number, Math, JSON and Object. Each case pins a built-in's result or its stable
// error code; the host-seamed Date/Intl/random tests and the budget cases live in
// interpreter_stdlib_host_tests.cpp.

#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/eval/number_text.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cmath>
#include <cstdint>
#include <expected>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;

int failures = 0;
using Outcome = std::expected<eval::Value, eval::EvalError>;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "interpreter_stdlib_eval: " << message << "\n";
        ++failures;
    }
}

Outcome run(const ir::Expr& expr, eval::Evaluator& evaluator) {
    eval::Scope scope;
    return evaluator.evaluate(expr, scope);
}

Outcome run(const ir::Expr& expr) {
    eval::Evaluator evaluator;
    return run(expr, evaluator);
}

ir::ExprPtr str(std::string value) {
    return ir::make_literal(std::move(value));
}

ir::ExprPtr integer(int value) {
    return ir::make_literal(std::int64_t{value});
}

ir::ExprPtr real(double value) {
    return ir::make_literal(value);
}

ir::ExprPtr flag(bool value) {
    return ir::make_literal(value);
}

ir::ExprPtr null_value() {
    return ir::make_literal(ir::Null{});
}

template<typename... Args> ir::ExprPtr call(std::string name, Args&&... args) {
    std::vector<ir::ExprPtr> operands;
    (operands.push_back(std::forward<Args>(args)), ...);
    return ir::make_call(std::move(name), std::move(operands));
}

template<typename... Args> ir::ExprPtr list_of(Args&&... args) {
    std::vector<ir::ExprPtr> elements;
    (elements.push_back(std::forward<Args>(args)), ...);
    return ir::make_array(std::move(elements));
}

ir::ExprPtr lambda(std::vector<std::string> params, ir::ExprPtr body) {
    return ir::make_lambda(std::move(params), std::move(body));
}

void expect_string(const ir::ExprPtr& expr, std::string_view expected, std::string_view what) {
    auto value = run(*expr);
    check(value.has_value() && value->as_string() != nullptr && *value->as_string() == expected,
          std::string(what) + " expected `" + std::string(expected) + "`");
}

void expect_int(const ir::ExprPtr& expr, int expected, std::string_view what) {
    auto value = run(*expr);
    check(value.has_value() && value->as_int() != nullptr && *value->as_int() == expected,
          std::string(what) + " expected int " + std::to_string(expected));
}

void expect_float(const ir::ExprPtr& expr, double expected, std::string_view what) {
    auto value = run(*expr);
    const bool ok =
        value.has_value() && value->is_number() &&
        (std::isnan(expected) ? std::isnan(value->number()) : value->number() == expected);
    check(ok, std::string(what) + " expected float " + std::to_string(expected));
}

void expect_bool(const ir::ExprPtr& expr, bool expected, std::string_view what) {
    auto value = run(*expr);
    check(value.has_value() && value->as_bool() != nullptr && *value->as_bool() == expected,
          std::string(what) + " expected bool " + (expected ? "true" : "false"));
}

void expect_null(const ir::ExprPtr& expr, std::string_view what) {
    auto value = run(*expr);
    check(value.has_value() && value->is_null(), std::string(what) + " expected null");
}

void expect_error(const ir::ExprPtr& expr, std::string_view code, std::string_view what) {
    auto value = run(*expr);
    check(!value.has_value() && value.error().code == code,
          std::string(what) + " expected error " + std::string(code) +
              (value ? " (got a value)" : " (got " + value.error().code + ")"));
}

ir::ExprPtr items_value() {
    return list_of(str("a"), str("b"), str("c"));
}

ir::ExprPtr numbers_value() {
    return list_of(integer(1), integer(2), integer(3), integer(4));
}

ir::ExprPtr parsed_object() {
    return call("jsonParse", str("{\"a\":1,\"b\":[true,null,\"x\"],\"c\":{\"k\":2.5}}"));
}

ir::ExprPtr object_value() {
    return call("objectOf", str("a"), integer(1), str("b"), integer(2));
}

void test_array_builtins() {
    expect_string(call("arrayJoin", list_of(str("a"), str("b"), str("c")), str(", ")), "a, b, c",
                  "join with separator");
    expect_string(call("arrayJoin", list_of(str("a"), null_value(), str("c"))), "a,,c",
                  "join treats null as empty");
    expect_string(call("valueAt", items_value(), integer(-1)), "c", "at negative index");
    expect_null(call("valueAt", items_value(), integer(5)), "at out of range is null");
    expect_string(call("valueAt", str("hé"), integer(1)), "é", "string at counts code points");
    expect_string(call("valueAt", str("abc"), integer(-1)), "c", "string at negative index");
    expect_int(call("valueIndexOf", list_of(integer(1), integer(2), integer(2)), integer(2)), 1,
               "indexOf list");
    expect_int(
        call("valueIndexOf", list_of(integer(1), integer(2), integer(1)), integer(1), integer(1)),
        2, "indexOf from index");
    expect_int(call("valueLastIndexOf", list_of(integer(1), integer(2), integer(1)), integer(1)), 2,
               "lastIndexOf list");
    expect_int(call("valueIndexOf", str("ababa"), str("ba")), 1, "indexOf string");
    expect_int(call("valueLastIndexOf", str("ababa"), str("ba")), 3, "lastIndexOf string");
    expect_int(call("valueIndexOf", items_value(), str("z")), -1, "indexOf missing");
    expect_string(call("valueConcat", str("a"), str("b"), integer(2)), "ab2", "string concat");
    auto concatenated = run(*call("valueConcat", items_value(), list_of(str("d")), str("e")));
    check(concatenated && concatenated->as_list() && concatenated->as_list()->size() == 5,
          "list concat appends list elements and scalars");
    auto flat =
        run(*call("arrayFlat", list_of(integer(1), list_of(integer(2), list_of(integer(3))))));
    check(flat && flat->as_list() && flat->as_list()->size() == 3, "flat depth 1");
    auto flat2 = run(*call(
        "arrayFlat", list_of(integer(1), list_of(integer(2), list_of(integer(3)))), integer(2)));
    check(flat2 && flat2->as_list() && flat2->as_list()->size() == 3 &&
              flat2->as_list()->at(2).as_int() != nullptr && *flat2->as_list()->at(2).as_int() == 3,
          "flat depth 2");
    auto reversed = run(*call("arrayReversed", items_value()));
    check(reversed && reversed->as_list() && reversed->as_list()->size() == 3 &&
              *reversed->as_list()->at(0).as_string() == "c",
          "toReversed returns a reversed copy");
    auto spliced = run(*call("arrayToSpliced", items_value(), integer(1), integer(1), str("x")));
    check(spliced && spliced->as_list() && spliced->as_list()->size() == 3 &&
              *spliced->as_list()->at(1).as_string() == "x",
          "toSpliced inserts and removes on a copy");
    auto with = run(*call("arrayWith", items_value(), integer(0), str("z")));
    check(with && with->as_list() && *with->as_list()->at(0).as_string() == "z",
          "with replaces one element on a copy");
    expect_error(call("arrayWith", items_value(), integer(9), str("z")), "TESSERA_IR_EVAL_RANGE",
                 "with out of range");
    auto pushed = run(*call("arrayPush", items_value(), str("d"), str("e")));
    check(pushed && pushed->as_list() && pushed->as_list()->size() == 5,
          "push returns an appended copy");
    auto sliced = run(*call("arraySlice", items_value(), integer(1)));
    check(sliced && sliced->as_list() && sliced->as_list()->size() == 2, "slice from an index");
    expect_string(call("arraySlice", str("héllo"), integer(1), integer(3)), "él",
                  "string slice counts code points");
}

void test_array_callbacks() {
    auto mapped =
        run(*call("arrayMap", numbers_value(),
                  lambda({"x", "i"}, ir::make_binary("+", ir::make_ref("x"), ir::make_ref("i")))));
    check(mapped && mapped->as_list() && mapped->as_list()->size() == 4 &&
              *mapped->as_list()->at(3).as_int() == 7,
          "arrayMap passes item and index");
    auto filtered = run(*call("arrayFilter", numbers_value(),
                              lambda({"x"}, ir::make_binary(">", ir::make_ref("x"), integer(2)))));
    check(filtered && filtered->as_list() && filtered->as_list()->size() == 2,
          "arrayFilter keeps matching items");
    auto found = run(*call("arrayFind", numbers_value(),
                           lambda({"x"}, ir::make_binary("==", ir::make_ref("x"), integer(3)))));
    check(found && found->as_int() && *found->as_int() == 3, "arrayFind returns the item");
    expect_null(call("arrayFind", numbers_value(),
                     lambda({"x"}, ir::make_binary(">", ir::make_ref("x"), integer(9)))),
                "arrayFind missing is null");
    expect_int(call("arrayFindIndex", numbers_value(),
                    lambda({"x"}, ir::make_binary(">", ir::make_ref("x"), integer(2)))),
               2, "arrayFindIndex returns the index");
    expect_bool(call("arraySome", numbers_value(),
                     lambda({"x"}, ir::make_binary("==", ir::make_ref("x"), integer(4)))),
                true, "arraySome true");
    expect_bool(call("arrayEvery", numbers_value(),
                     lambda({"x"}, ir::make_binary(">", ir::make_ref("x"), integer(0)))),
                true, "arrayEvery true");
    auto reduced = run(
        *call("arrayReduce", numbers_value(),
              lambda({"acc", "x"}, ir::make_binary("+", ir::make_ref("acc"), ir::make_ref("x"))),
              integer(10)));
    check(reduced && reduced->as_int() && *reduced->as_int() == 20, "arrayReduce with initial");
    auto reduced_no_init = run(
        *call("arrayReduce", numbers_value(),
              lambda({"acc", "x"}, ir::make_binary("+", ir::make_ref("acc"), ir::make_ref("x")))));
    check(reduced_no_init && reduced_no_init->as_int() && *reduced_no_init->as_int() == 10,
          "arrayReduce without initial starts at the first item");
    expect_error(call("arrayReduce", list_of(), lambda({"acc", "x"}, ir::make_ref("acc"))),
                 "TESSERA_IR_EVAL_TYPE", "arrayReduce of an empty list without initial");
    auto flat_mapped =
        run(*call("arrayFlatMap", list_of(integer(1), integer(2)),
                  lambda({"x"}, list_of(ir::make_ref("x"),
                                        ir::make_binary("*", ir::make_ref("x"), integer(10))))));
    check(flat_mapped && flat_mapped->as_list() && flat_mapped->as_list()->size() == 4 &&
              *flat_mapped->as_list()->at(3).as_int() == 20,
          "arrayFlatMap flattens one level");
    auto sorted = run(*call("arraySort", list_of(integer(3), integer(1), integer(2))));
    check(sorted && sorted->as_list() && *sorted->as_list()->at(0).as_int() == 1 &&
              *sorted->as_list()->at(2).as_int() == 3,
          "arraySort default order");
    auto sorted_desc =
        run(*call("arraySort", list_of(integer(1), integer(3), integer(2)),
                  lambda({"a", "b"}, ir::make_binary("-", ir::make_ref("b"), ir::make_ref("a")))));
    check(sorted_desc && sorted_desc->as_list() && *sorted_desc->as_list()->at(0).as_int() == 3,
          "arraySort custom comparator");
    auto for_eached = run(*call("arrayForEach", numbers_value(), lambda({"x"}, ir::make_ref("x"))));
    check(for_eached && for_eached->is_null(), "arrayForEach returns null");
    auto last_even = run(*call(
        "arrayFindLast", numbers_value(),
        lambda({"x"}, ir::make_binary("==", ir::make_binary("%", ir::make_ref("x"), integer(2)),
                                      integer(0)))));
    check(last_even && last_even->as_int() && *last_even->as_int() == 4,
          "arrayFindLast searches from the end");
    expect_int(call("arrayFindLastIndex", numbers_value(),
                    lambda({"x"}, ir::make_binary("==", ir::make_ref("x"), integer(2)))),
               1, "arrayFindLastIndex searches from the end");
    auto reduced_right = run(
        *call("arrayReduceRight", list_of(str("a"), str("b"), str("c")),
              lambda({"acc", "x"}, ir::make_binary("+", ir::make_ref("acc"), ir::make_ref("x"))),
              str("")));
    check(reduced_right && reduced_right->as_string() && *reduced_right->as_string() == "cba",
          "arrayReduceRight folds right to left");
    auto from_text = run(*call("arrayFrom", str("abc")));
    check(from_text && from_text->as_list() && from_text->as_list()->size() == 3 &&
              *from_text->as_list()->at(1).as_string() == "b",
          "Array.from splits a string by code point");
    auto from_text_mapped = run(
        *call("arrayFrom", str("ab"),
              lambda({"ch", "i"}, ir::make_binary("+", ir::make_ref("ch"), ir::make_ref("i")))));
    check(from_text_mapped && from_text_mapped->as_list() &&
              *from_text_mapped->as_list()->at(0).as_string() == "a0",
          "Array.from maps elements");
}

void test_string_and_number_builtins() {
    expect_string(call("stringCharAt", str("héllo"), integer(1)), "é", "charAt");
    expect_string(call("stringCharAt", str("abc"), integer(9)), "", "charAt out of range");
    expect_int(call("stringCharCodeAt", str("A"), integer(0)), 65, "charCodeAt");
    expect_float(call("stringCharCodeAt", str("A"), integer(5)), std::nan(""),
                 "charCodeAt out of range is NaN");
    expect_string(call("stringFromCharCode", integer(65), integer(66)), "AB", "fromCharCode");
    expect_string(call("stringFromCharCode", integer(0xE9)), "é", "fromCharCode UTF-8");
    expect_string(call("stringPadStart", str("7"), integer(3), str("0")), "007", "padStart");
    expect_string(call("stringPadEnd", str("ab"), integer(5), str("xy")), "abxyx", "padEnd");
    expect_string(call("stringRepeat", str("ab"), integer(3)), "ababab", "repeat");
    expect_error(call("stringRepeat", str("ab"), integer(-1)), "TESSERA_IR_EVAL_RANGE",
                 "repeat negative");
    expect_string(call("stringSubstring", str("hello"), integer(1), integer(4)), "ell",
                  "substring");
    expect_string(call("stringSubstring", str("hello"), integer(4), integer(1)), "ell",
                  "substring swaps bounds");
    expect_string(call("stringTrimStart", str("  hi ")), "hi ", "trimStart");
    expect_string(call("stringTrimEnd", str(" hi  ")), " hi", "trimEnd");
    auto split = run(*call("stringSplit", str("a,b,c"), str(","), integer(2)));
    check(split && split->as_list() && split->as_list()->size() == 2 &&
              *split->as_list()->at(1).as_string() == "b",
          "split with limit");
    auto split_empty = run(*call("stringSplit", str("abc"), str("")));
    check(split_empty && split_empty->as_list() && split_empty->as_list()->size() == 3,
          "split on empty separator by code point");
    auto split_omitted = run(*call("stringSplit", str("ab")));
    check(split_omitted && split_omitted->as_list() && split_omitted->as_list()->size() == 1 &&
              *split_omitted->as_list()->at(0).as_string() == "ab",
          "split with an omitted separator yields the whole string");
    expect_string(call("stringReplace", str("ab"), str(""), str("-")), "-ab",
                  "replace with an empty search inserts at the start");
    expect_string(call("stringReplace", str("a-b-c"), str("-"), str("_")), "a_b-c", "replace");
    expect_string(call("stringReplaceAll", str("a-b-c"), str("-"), str("_")), "a_b_c",
                  "replaceAll");
    expect_string(call("stringFrom", integer(42)), "42", "String(number)");
    expect_string(call("stringFrom", flag(true)), "true", "String(bool)");
    expect_string(call("stringFrom", null_value()), "null", "String(null)");
    expect_int(call("numberFrom", str("  42 ")), 42, "Number('42')");
    expect_float(call("numberFrom", str("1.5")), 1.5, "Number('1.5')");
    expect_int(call("numberFrom", flag(true)), 1, "Number(true)");
    expect_int(call("numberFrom", null_value()), 0, "Number(null)");
    expect_float(call("numberFrom", str("nope")), std::nan(""), "Number('nope') is NaN");
    expect_int(call("numberParseInt", str("12px")), 12, "parseInt leading scan");
    expect_int(call("numberParseInt", str("0x10"), integer(16)), 16, "parseInt hex");
    expect_float(call("numberParseInt", str("zz")), std::nan(""), "parseInt NaN");
    expect_float(call("numberParseFloat", str("3.5px")), 3.5, "parseFloat leading scan");
    expect_float(call("numberParseFloat", str(".5")), 0.5, "parseFloat leading dot");
    expect_string(call("numberToString", integer(255), integer(16)), "ff", "toString radix");
    expect_string(call("numberToString", real(1.5)), "1.5", "toString decimal");
}

void test_math_and_number_statics() {
    expect_int(call("mathMax", integer(1), integer(9), integer(4)), 9, "Math.max ints");
    expect_float(call("mathMax"), -INFINITY, "Math.max() is -Infinity");
    expect_float(call("mathMin"), INFINITY, "Math.min() is +Infinity");
    expect_float(call("mathMax", real(1.5), real(std::nan(""))), std::nan(""), "Math.max with NaN");
    expect_float(call("mathPow", real(2.0), real(10.0)), 1024.0, "Math.pow");
    expect_float(call("mathSqrt", integer(9)), 3.0, "Math.sqrt");
    expect_float(call("mathTrunc", real(-2.9)), -2.0, "Math.trunc");
    expect_float(call("mathSign", real(-3.0)), -1.0, "Math.sign");
    expect_float(call("mathHypot", real(3.0), real(4.0)), 5.0, "Math.hypot");
    expect_float(call("mathAcosh", integer(1)), 0.0, "Math.acosh");
    expect_float(call("mathCosh", integer(0)), 1.0, "Math.cosh");
    expect_float(call("mathFround", real(0.1)), static_cast<double>(static_cast<float>(0.1)),
                 "Math.fround");
    expect_int(call("mathClz32", integer(0)), 32, "Math.clz32");
    expect_int(call("mathImul", integer(3), integer(4)), 12, "Math.imul");
    expect_float(call("mathPi"), 3.14159265358979323846, "Math.PI");
    expect_float(call("mathE"), 2.71828182845904523536, "Math.E");
    expect_bool(call("numberIsFinite", integer(3)), true, "Number.isFinite int");
    expect_bool(call("numberIsFinite", real(INFINITY)), false, "Number.isFinite inf");
    expect_bool(call("numberIsFinite", str("3")), false, "Number.isFinite non-number");
    expect_bool(call("numberIsNaN", real(std::nan(""))), true, "Number.isNaN");
    expect_bool(call("numberIsNaN", str("NaN")), false, "Number.isNaN non-number");
    expect_bool(call("numberIsInteger", real(2.0)), true, "Number.isInteger 2.0");
    expect_bool(call("numberIsInteger", real(2.5)), false, "Number.isInteger 2.5");
    expect_bool(call("numberIsSafeInteger", real(9007199254740992.0)), false,
                "Number.isSafeInteger boundary");
    expect_float(call("numberMaxSafeInteger"), 9007199254740991.0, "Number.MAX_SAFE_INTEGER");
    expect_float(call("numberNaN"), std::nan(""), "Number.NaN");
}

// The evaluator calls the runtime libm. GCC folds a constant `std::cbrt(27.0)` to the correctly
// rounded 3.0, while glibc's cbrt returns one ulp above it, so the expected value is computed at
// run time as well.
double runtime_cbrt(double x) {
    volatile double argument = x;
    return std::cbrt(argument);
}

struct UnaryMathCase {
    const char* name;
    double argument;
    double expected;
};

void test_math_function_table() {
    const UnaryMathCase cases[] = {
        {"mathSqrt", 9.0, 3.0},  {"mathCbrt", 27.0, runtime_cbrt(27.0)},
        {"mathExp", 0.0, 1.0},   {"mathExpm1", 0.0, 0.0},
        {"mathLog", 1.0, 0.0},   {"mathLog1p", 0.0, 0.0},
        {"mathLog2", 8.0, 3.0},  {"mathLog10", 1000.0, 3.0},
        {"mathSin", 0.0, 0.0},   {"mathCos", 0.0, 1.0},
        {"mathTan", 0.0, 0.0},   {"mathAsin", 0.0, 0.0},
        {"mathAcos", 1.0, 0.0},  {"mathAtan", 0.0, 0.0},
        {"mathSinh", 0.0, 0.0},  {"mathCosh", 0.0, 1.0},
        {"mathTanh", 0.0, 0.0},  {"mathAsinh", 0.0, 0.0},
        {"mathAcosh", 1.0, 0.0}, {"mathAtanh", 0.0, 0.0},
    };
    for (const UnaryMathCase& item : cases) {
        expect_float(call(item.name, real(item.argument)), item.expected, item.name);
    }
    expect_float(call("mathAtan2", real(1.0), real(1.0)), std::atan2(1.0, 1.0), "Math.atan2");
    expect_float(call("mathPow", real(2.0), real(0.5)), std::sqrt(2.0), "Math.pow fractional");
    expect_float(call("mathLn2"), std::log(2.0), "Math.LN2");
    expect_float(call("mathLn10"), std::log(10.0), "Math.LN10");
    expect_float(call("mathLog2e"), 1.0 / std::log(2.0), "Math.LOG2E");
    expect_float(call("mathLog10e"), std::numbers::log10e_v<double>, "Math.LOG10E");
    expect_float(call("mathSqrt1_2"), std::sqrt(0.5), "Math.SQRT1_2");
    expect_float(call("mathSqrt2"), std::sqrt(2.0), "Math.SQRT2");
    expect_float(call("numberEpsilon"), std::numeric_limits<double>::epsilon(), "Number.EPSILON");
    expect_float(call("numberMaxValue"), std::numeric_limits<double>::max(), "Number.MAX_VALUE");
    expect_float(call("numberMinValue"), std::numeric_limits<double>::denorm_min(),
                 "Number.MIN_VALUE");
    expect_float(call("numberPositiveInfinity"), INFINITY, "Number.POSITIVE_INFINITY");
    expect_float(call("numberNegativeInfinity"), -INFINITY, "Number.NEGATIVE_INFINITY");
    expect_float(call("numberMinSafeInteger"), -9007199254740991.0, "Number.MIN_SAFE_INTEGER");
    expect_error(call("numberToString", real(1.5), integer(16)), "TESSERA_IR_EVAL_UNSUPPORTED",
                 "toString of a float with a radix is unsupported");
}

void test_json_and_object_builtins() {
    auto value = run(*parsed_object());
    check(value && value->as_json() && value->as_json()->kind == eval::JsonValue::Kind::Object,
          "JSON.parse yields a JSON object");
    expect_string(call("jsonStringify", parsed_object()),
                  "{\"a\":1,\"b\":[true,null,\"x\"],\"c\":{\"k\":2.5}}", "JSON.stringify compact");
    auto pretty = run(
        *call("jsonStringify", call("jsonParse", str("{\"a\":[1]}")), null_value(), integer(2)));
    check(pretty && pretty->as_string() && *pretty->as_string() == "{\n  \"a\": [\n    1\n  ]\n}",
          "JSON.stringify with indent");
    expect_string(call("jsonStringify", str("a\"b\n")), "\"a\\\"b\\n\"", "JSON escape");
    expect_string(call("stringFrom", call("jsonParse", str("\"\\u0041\\n\""))), "A\n",
                  "JSON.parse escapes");
    expect_error(call("jsonParse", str("{\"a\":}")), "TESSERA_IR_EVAL_JSON", "JSON.parse invalid");
    expect_error(call("jsonParse", str("[1,2")), "TESSERA_IR_EVAL_JSON", "JSON.parse unterminated");
    expect_float(call("numberFrom", call("jsonParse", str("1e999"))), INFINITY,
                 "JSON.parse overflow to Infinity");
    expect_string(call("jsonStringify", real(std::nan(""))), "null", "JSON.stringify NaN");
    expect_string(call("stringFrom", call("jsonParse", str("[1, null, \"x\"]"))), "1,,x",
                  "String(JSON array) joins like Array.prototype.toString");
    expect_int(call("length", call("jsonParse", str("[1,2,3]"))), 3, "length of JSON array");
    expect_bool(call("includes", call("jsonParse", str("[1,2,3]")), integer(2)), true,
                "includes on JSON array");
    expect_bool(call("mapHas", call("jsonParse", str("{\"a\":1}")), str("a")), true,
                "mapHas on JSON object");
    expect_float(
        call("numberFrom", call("indexGet", call("jsonParse", str("{\"a\":7}")), str("a"))), 7.0,
        "indexGet on JSON object");
    expect_float(call("numberFrom", call("indexGet", call("jsonParse", str("[4,5]")), integer(1))),
                 5.0, "indexGet on JSON array");
    expect_int(call("indexGet", object_value(), str("b")), 2, "objectOf reads a member");
    expect_string(
        call("jsonStringify", call("objectOf", str("a"), integer(1), str("b"), integer(2))),
        "{\"a\":1,\"b\":2}", "objectOf preserves insertion order");
    expect_string(
        call("jsonStringify", call("objectMerge", object_value(),
                                   call("objectOf", str("b"), integer(9), str("c"), integer(3)))),
        "{\"a\":1,\"b\":9,\"c\":3}", "objectMerge overwrites later keys");
    expect_string(
        call("jsonStringify", call("objectMerge", call("objectOf", str("a"), integer(1)),
                                   call("objectOf", str("x"), integer(0)),
                                   call("objectOf", str("a"), integer(7), str("b"), integer(2)))),
        "{\"a\":7,\"x\":0,\"b\":2}", "objectMerge folds several sources in order");
    expect_string(call("jsonStringify",
                       call("objectMerge", null_value(), call("objectOf", str("k"), integer(1)))),
                  "{\"k\":1}", "objectMerge treats null as empty");
    auto entries = run(*call("objectEntries", object_value()));
    check(entries && entries->as_list() && entries->as_list()->size() == 2 &&
              entries->as_list()->at(0).as_list() &&
              *entries->as_list()->at(0).as_list()->at(0).as_string() == "a",
          "Object.entries returns [key, value] pairs");
    expect_string(call("jsonStringify",
                       call("objectFromEntries",
                            list_of(list_of(str("k"), integer(1)), list_of(str("k"), integer(2))))),
                  "{\"k\":2}", "Object.fromEntries last key wins");
    auto keys = run(*call("mapKeys", object_value()));
    check(keys && keys->as_list() && keys->as_list()->size() == 2 &&
              *keys->as_list()->at(1).as_string() == "b",
          "Object.keys reads a JSON object");
    auto values = run(*call("mapValues", object_value()));
    check(values && values->as_list() && values->as_list()->size() == 2 &&
              values->as_list()->at(0).as_int() != nullptr &&
              *values->as_list()->at(0).as_int() == 1,
          "Object.values reads a JSON object");
    expect_string(call("stringFrom", call("jsonParse", str("\"\\uD83D\\uDE00\""))),
                  "\xF0\x9F\x98\x80", "JSON.parse joins a surrogate pair");
}

} // namespace

int main() {
    test_array_builtins();
    test_array_callbacks();
    test_string_and_number_builtins();
    test_math_and_number_statics();
    test_math_function_table();
    test_json_and_object_builtins();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "interpreter_stdlib_eval: ok\n";
    return 0;
}
