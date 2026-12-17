// SPDX-License-Identifier: MIT

// ir::numeric_expr_type (#1887 slice 5): the C++ usual arithmetic conversions on the numeric type
// table, with unknown operands staying unknown.

#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/numeric_expr_type.hpp"

#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ir = tessera::compiler::ir;

namespace {

int failures = 0;

void check_eq(const std::string& actual, const std::string& expected, const char* what) {
    if (actual != expected) {
        std::fprintf(stderr, "FAIL: %s: got \"%s\", want \"%s\"\n", what, actual.c_str(),
                     expected.c_str());
        ++failures;
    }
}

const std::map<std::string, std::string>& declared() {
    static const std::map<std::string, std::string> types = {
        {"a8", "int8_t"},    {"u8", "uint8_t"},     {"i16", "int16_t"},  {"u16", "uint16_t"},
        {"i", "int"},        {"i32", "int32_t"},    {"u32", "uint32_t"}, {"i64", "int64_t"},
        {"u64", "uint64_t"}, {"f", "float"},        {"d", "double"},     {"b", "bool"},
        {"s", "string"},     {"o", "optional<int>"}};
    return types;
}

std::string type_of(const ir::Expr& expr, bool lenient = false) {
    const auto resolver = [](const ir::Expr& ref) {
        const auto found = declared().find(ref.id);
        return found == declared().end() ? std::string{} : found->second;
    };
    return lenient ? ir::numeric_expr_type_lenient(expr, resolver)
                   : ir::numeric_expr_type(expr, resolver);
}

ir::ExprPtr r(const char* id) {
    return ir::make_ref(id);
}
ir::ExprPtr n(std::int64_t value) {
    return ir::make_literal(value);
}
ir::ExprPtr x(double value) {
    return ir::make_literal(value);
}
ir::ExprPtr bin(const char* op, ir::ExprPtr a, ir::ExprPtr b) {
    return ir::make_binary(op, std::move(a), std::move(b));
}
std::vector<ir::ExprPtr> args(ir::ExprPtr only) {
    std::vector<ir::ExprPtr> list;
    list.push_back(std::move(only));
    return list;
}
std::string arith(const char* left, const char* right) {
    return type_of(*bin("+", r(left), r(right)));
}

void test_promotion() {
    check_eq(arith("a8", "a8"), "int", "int8 + int8 promotes to int");
    check_eq(arith("u8", "u16"), "int", "uint8 + uint16 promotes to int");
    check_eq(arith("i16", "u16"), "int", "int16 + uint16 promotes to int");
    check_eq(arith("i", "i"), "int", "int + int");
    check_eq(arith("i32", "i32"), "int", "int32_t is int");
    check_eq(arith("b", "b"), "int", "bool + bool is int");
}

void test_signedness() {
    check_eq(arith("i", "u32"), "uint32_t", "int + uint32_t is unsigned");
    check_eq(arith("i64", "u32"), "int64_t", "int64 can hold every uint32");
    check_eq(arith("i64", "u64"), "uint64_t", "int64 + uint64 is unsigned");
    check_eq(arith("i", "u64"), "uint64_t", "int + uint64 is unsigned");
    check_eq(arith("u32", "u64"), "uint64_t", "same signedness gives the wider");
    check_eq(arith("i32", "i64"), "int64_t", "int32 + int64 is int64");
    check_eq(arith("u8", "i"), "int", "a promoted uint8 does not win over int");
}

void test_floating() {
    check_eq(arith("f", "f"), "float", "float + float stays float");
    check_eq(arith("f", "d"), "double", "float + double is double");
    check_eq(arith("f", "i64"), "float", "float + int64 is float, as in C++");
    check_eq(arith("u32", "d"), "double", "an integer converts to the floating operand");
    check_eq(type_of(*bin("/", r("i"), r("i"))), "int", "int / int is C++ integer division");
    check_eq(type_of(*bin("%", r("u32"), r("i"))), "uint32_t", "% follows the same conversions");
}

void test_literals() {
    check_eq(type_of(*n(3)), "int", "an integer literal is int");
    check_eq(type_of(*n(5000000000)), "int64_t", "a large literal is int64_t");
    check_eq(type_of(*x(0.5)), "double", "a fractional literal is double");
    check_eq(type_of(*bin("+", r("u32"), n(1))), "uint32_t", "uint32 + 1");
    check_eq(type_of(*bin("*", r("f"), x(0.5))), "double", "strict: float * 0.5 is double");
    check_eq(type_of(*bin("*", r("f"), x(0.5)), true), "float", "lenient: the literal adapts");
    check_eq(type_of(*bin("*", r("i"), x(0.5)), true), "double", "lenient: int * 0.5 is double");
    check_eq(type_of(*x(0.5), true), "", "lenient: a bare literal has no type of its own");
    check_eq(type_of(*bin("+", n(1), n(2)), true), "", "lenient: literal-only is untyped");
    check_eq(type_of(*bin("+", n(1), r("i")), true), "int", "lenient: literal + ref is typed");
}

void test_bool_and_unary() {
    check_eq(type_of(*bin("<", r("i"), r("u32"))), "bool", "a comparison is bool");
    check_eq(type_of(*bin("&&", r("b"), r("b"))), "bool", "&& is bool");
    check_eq(type_of(*ir::make_unary("!", r("i"))), "bool", "! is bool");
    check_eq(type_of(*ir::make_unary("-", r("a8"))), "int", "unary - promotes");
    check_eq(type_of(*ir::make_unary("-", r("u32"))), "uint32_t", "unary - keeps unsigned");
    check_eq(type_of(*r("b")), "bool", "a bool ref is bool");
}

void test_conditional_and_calls() {
    check_eq(type_of(*ir::make_conditional(r("b"), r("i"), r("u32"))), "uint32_t",
             "a conditional has the common type");
    check_eq(type_of(*ir::make_conditional(r("b"), r("i"), r("s"))), "",
             "a string branch is unknown");
    const auto call = [](const char* name, std::vector<ir::ExprPtr> args) {
        return type_of(*ir::make_call(name, std::move(args)));
    };
    std::vector<ir::ExprPtr> two;
    two.push_back(r("i"));
    two.push_back(r("d"));
    check_eq(call("max", std::move(two)), "double", "max is the common operand type");
    check_eq(call("floor", args(r("d"))), "int", "floor is int");
    check_eq(call("parseIntOr", args(r("s"))), "int", "parseIntOr is int");
    check_eq(call("toFloat", args(r("i"))), "double", "toFloat is double");
    check_eq(call("int8_t", args(r("d"))), "int8_t", "a numeric type call is that type");
    check_eq(call("mystery", args(r("i"))), "", "an unknown call is unknown");
}

void test_unknown_never_guesses() {
    check_eq(arith("i", "unknown"), "", "an unresolved ref makes the sum unknown");
    check_eq(arith("s", "i"), "", "a string operand is unknown");
    check_eq(arith("o", "i"), "", "an optional ref is unknown without ??");
    check_eq(type_of(*r("unknown")), "", "an unresolved ref is unknown");
    check_eq(type_of(*ir::make_template({})), "", "a template is not numeric");
    check_eq(type_of(*ir::make_coalesce(r("o"), n(0))), "int", "optional<int> ?? 0 is int");
    check_eq(type_of(*ir::make_coalesce(r("i"), n(0))), "",
             "?? over a non optional ref is unknown");
    check_eq(type_of(*bin("+", r("i"), ir::make_template({}))), "", "int + template is unknown");
}

void test_list_index_uses_resolver() {
    const auto index = ir::make_list_index(r("i"), r("i"), n(0));
    const auto resolver = [](const ir::Expr&) { return std::string("uint8_t"); };
    check_eq(ir::numeric_expr_type(*index, resolver), "uint8_t", "ListIndex asks the resolver");
}

void test_common_type_helper() {
    check_eq(ir::common_numeric_type("int", "uint32_t"), "uint32_t", "helper: sign mix");
    check_eq(ir::common_numeric_type("int", "string"), "", "helper: not numeric");
}

} // namespace

int main() {
    test_promotion();
    test_signedness();
    test_floating();
    test_literals();
    test_bool_and_unary();
    test_conditional_and_calls();
    test_unknown_never_guesses();
    test_list_index_uses_resolver();
    test_common_type_helper();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    return 0;
}
