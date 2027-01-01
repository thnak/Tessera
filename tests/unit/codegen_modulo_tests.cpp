// SPDX-License-Identifier: MIT

// `%` in generated C++ (#1887 slice 4, ir-v1-expr.md section 4.1): int remainder with the sign of
// the dividend, total for a non-literal divisor, an error for a literal zero divisor and for a
// float operand.

#include "codegen_sample_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace {

namespace ir = tessera::compiler::ir;
namespace codegen = tessera::compiler::codegen;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

ir::IrModule module_with_count_expr(ir::ExprPtr value) {
    ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    module.components[0].handlers[0].actions[0].value = std::move(value);
    return module;
}

std::string generated_text(const ir::IrModule& module) {
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    if (!result || result->empty()) {
        return {};
    }
    return (*result)[0].text;
}

bool has(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

ir::ExprPtr int_literal(std::int64_t value) {
    return ir::make_literal(value);
}

void test_literal_divisor_is_a_plain_c_remainder() {
    const std::string text = generated_text(
        module_with_count_expr(ir::make_binary("%", ir::make_ref("state::count"), int_literal(3))));
    check(has(text, "(state_count_ % 3)"), "an int % a non-zero literal is a plain C++ remainder");
}

void test_non_literal_divisor_is_total() {
    const std::string text = generated_text(
        module_with_count_expr(ir::make_binary("%", int_literal(7), ir::make_ref("state::count"))));
    check(has(text, "denominator == 0 || denominator == -1 ? 0 : numerator % denominator"),
          "a non-literal divisor goes through the total form (x % 0 and x % -1 are 0)");
    check(has(text, "(7, state_count_)"), "each operand is evaluated once, in order");
}

void test_minus_one_literal_uses_the_total_form() {
    const std::string text = generated_text(module_with_count_expr(
        ir::make_binary("%", ir::make_ref("state::count"), int_literal(-1))));
    check(has(text, "denominator == -1"), "INT_MIN % -1 never reaches the C++ operator");
}

// #1887 slice 3a: `double` is accepted wherever `float` is (a state cell, a record-free scalar
// read), and generates the same C++ type.
void test_double_state() {
    ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    module.components[0].state.push_back(
        {"state::ratio", "ratio", "double", ir::make_literal(0.5)});
    ir::Action set;
    set.kind = ir::ActionKind::Set;
    set.target = "state::ratio";
    set.value = ir::make_literal(0.25);
    module.components[0].handlers[0].actions.push_back(std::move(set));
    const std::string text = generated_text(module);
    check(has(text, "double state_ratio_ = 0.5;"), "a double state cell is a C++ double");
    check(has(text, "set_state(state_ratio_, 0.25,"), "a double cell takes a numeric literal");
}

// #1887 slice 5: `int / int` is C++ integer division; any float operand keeps float division.
void test_int_division() {
    const std::string plain = generated_text(
        module_with_count_expr(ir::make_binary("/", ir::make_ref("state::count"), int_literal(3))));
    check(has(plain, "(state_count_ / 3)"), "an int / a non-zero literal is a plain C++ division");
    const std::string total = generated_text(
        module_with_count_expr(ir::make_binary("/", int_literal(7), ir::make_ref("state::count"))));
    check(has(total, "denominator == 0 ? 0 : denominator == -1 ?") &&
              has(total, "numerator / denominator"),
          "a non-literal divisor goes through the total form (x / 0 is 0, INT_MIN / -1 wraps)");
    const std::string wide = generated_text(module_with_count_expr(ir::make_call("toInt", [] {
        std::vector<ir::ExprPtr> args;
        args.push_back(ir::make_binary("/", ir::make_ref("state::count"), ir::make_literal(2.0)));
        return args;
    }())));
    check(has(wide, "static_cast<double>(state_count_) / static_cast<double>(2.0)"),
          "a float operand keeps float division");
    check(generated_text(module_with_count_expr(
                             ir::make_binary("/", ir::make_ref("state::count"), int_literal(0))))
              .empty(),
          "a literal zero divisor is an error");
}

// `std::min`/`std::max` deduce one type: a floating operand casts them all (an event `float` with
// a literal did not compile).
void test_min_of_mixed_types() {
    const auto call = [](ir::ExprPtr left, ir::ExprPtr right) {
        std::vector<ir::ExprPtr> args;
        args.push_back(std::move(left));
        args.push_back(std::move(right));
        return ir::make_call("min", std::move(args));
    };
    const std::string mixed = generated_text(module_with_count_expr(ir::make_call("toInt", [&] {
        std::vector<ir::ExprPtr> args;
        args.push_back(call(ir::make_ref("state::count"), ir::make_literal(2.5)));
        return args;
    }())));
    check(has(mixed, "std::min(static_cast<double>(state_count_), static_cast<double>(2.5))"),
          "a floating operand puts the call in double");
    const std::string whole =
        generated_text(module_with_count_expr(call(ir::make_ref("state::count"), int_literal(3))));
    check(has(whole, "std::min(state_count_, 3)"), "an all-int call is unchanged");
}

void test_rejections() {
    check(generated_text(module_with_count_expr(
                             ir::make_binary("%", ir::make_ref("state::count"), int_literal(0))))
              .empty(),
          "a literal zero divisor is an error");
    check(generated_text(module_with_count_expr(ir::make_binary("%", ir::make_ref("state::count"),
                                                                ir::make_literal(2.5))))
              .empty(),
          "a float operand is an error");
}

} // namespace

int main() {
    test_literal_divisor_is_a_plain_c_remainder();
    test_non_literal_divisor_is_total();
    test_minus_one_literal_uses_the_total_form();
    test_double_state();
    test_int_division();
    test_min_of_mixed_types();
    test_rejections();
    return failures == 0 ? 0 : 1;
}
