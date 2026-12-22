// SPDX-License-Identifier: MIT

// Comparing two expressions that are both `const char*` in generated C++ (a conditional of string
// literals against a literal, as in the library `Item`): the comparison must read the characters,
// not the addresses. An operand that is already a std::string needs no wrapper.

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

ir::ExprPtr text(const char* value) {
    return ir::make_literal(std::string(value));
}

// `count > 0 ? then : other`.
ir::ExprPtr pick(ir::ExprPtr then, ir::ExprPtr other) {
    return ir::make_conditional(
        ir::make_binary(">", ir::make_ref("state::count"), ir::make_literal(std::int64_t{0})),
        std::move(then), std::move(other));
}

// The generated base of the sample module whose handler sets `count` to `condition ? 1 : 0`.
std::string generated_text(ir::ExprPtr condition) {
    ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    module.components[0].handlers[0].actions[0].value = ir::make_conditional(
        std::move(condition), ir::make_literal(std::int64_t{1}), ir::make_literal(std::int64_t{0}));
    const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
    return !result || result->empty() ? std::string() : (*result)[0].text;
}

bool has(const std::string& haystack, std::string_view needle) {
    return haystack.find(needle) != std::string::npos;
}

void test_literals_compare_as_text() {
    const std::string equal =
        generated_text(ir::make_binary("==", pick(text("list"), text("menu")), text("menu")));
    check(has(equal, "(std::string_view(((state_count_ > 0) ? \"list\" : \"menu\")) == \"menu\")"),
          "a conditional of literals == a literal compares characters");
    const std::string flipped =
        generated_text(ir::make_binary("!=", text("menu"), pick(text("list"), text("menu"))));
    check(has(flipped, "(std::string_view(\"menu\") != "), "the literal may be on the left");
}

void test_string_operand_is_unchanged() {
    const std::string mixed = generated_text(
        ir::make_binary("==", pick(ir::make_ref("prop::title"), text("menu")), text("menu")));
    check(!mixed.empty() && !has(mixed, "std::string_view(("),
          "a branch that is a std::string makes the operand one, so nothing is wrapped");
}

// `if ((a == b))` is an error under -Wparentheses-equality, which the generated code is built with.
void test_guard_has_no_extra_parentheses() {
    ir::IrModule module = tessera::test::codegen_sample::make_sample_module();
    ir::Action& action = module.components[0].handlers[0].actions[0];
    const auto guarded = [&](ir::ExprPtr guard) {
        action.guard = std::move(guard);
        const codegen::CodegenResult result = codegen::generate(module, {}, std::nullopt);
        return !result || result->empty() ? std::string() : (*result)[0].text;
    };
    const auto count_is = [](std::int64_t value) {
        return ir::make_binary("==", ir::make_ref("state::count"), ir::make_literal(value));
    };
    check(has(guarded(count_is(0)), "if (state_count_ == 0) {"), "an equality guard is bare");
    check(has(guarded(ir::make_binary("||", count_is(0), count_is(2))),
              "if (((state_count_ == 0) || (state_count_ == 2))) {"),
          "any other guard keeps its text");
}

} // namespace

int main() {
    test_literals_compare_as_text();
    test_string_operand_is_unchanged();
    test_guard_has_no_extra_parentheses();
    return failures == 0 ? 0 : 1;
}
