// SPDX-License-Identifier: MIT
//
// ADR-140 sections 1 and 2 (#1796): the IR halves of the dynamic value model: `typeof`,
// `isArray`, `checkCast`, `typeGuard`, the `unknown` and `tuple<...>` type spellings, and the
// additive `dynamicFeatures` list.

#include "ir_validate_util.hpp"

#include <string>
#include <utility>
#include <vector>

namespace {

using namespace ir_test;

ir::Action& handler_value(ir::IrModule& module) {
    return list(module).handlers[0].actions[0];
}

void test_dynamic_expressions_validate() {
    expect(
        "typeof of a state",
        [](ir::IrModule& m) {
            handler_value(m).value = ir::make_unary("typeof", ir::make_ref("state::n"));
        },
        "");
    expect(
        "Array.isArray of a list state",
        [](ir::IrModule& m) {
            std::vector<ir::ExprPtr> args;
            args.push_back(ir::make_ref("state::rows"));
            handler_value(m).value = ir::make_call("isArray", std::move(args));
        },
        "");
    expect(
        "Array.isArray needs one operand",
        [](ir::IrModule& m) { handler_value(m).value = ir::make_call("isArray", {}); }, kMalformed);
    expect(
        "a checked cast to a declared tuple type",
        [](ir::IrModule& m) {
            handler_value(m).value =
                ir::make_check_cast("tuple<int,string>", ir::make_ref("state::n"));
        },
        "");
    expect(
        "a checked cast to unknown",
        [](ir::IrModule& m) {
            handler_value(m).value = ir::make_check_cast("unknown", ir::make_ref("state::n"));
        },
        "");
    expect(
        "a user type guard binds its parameter for the predicate",
        [](ir::IrModule& m) {
            auto predicate = ir::make_binary("==", ir::make_unary("typeof", ir::make_ref("v")),
                                             ir::make_literal("number"));
            handler_value(m).value =
                ir::make_type_guard("v", ir::make_ref("state::n"), std::move(predicate));
        },
        "");
    expect(
        "a user type guard predicate over an unbound name is unresolved",
        [](ir::IrModule& m) {
            handler_value(m).value =
                ir::make_type_guard("v", ir::make_ref("state::n"), ir::make_ref("missing"));
        },
        kUnresolved);
    expect(
        "a malformed tuple type is rejected",
        [](ir::IrModule& m) {
            handler_value(m).value = ir::make_check_cast("tuple<int,>", ir::make_ref("state::n"));
        },
        kUnsupported);
}

void test_dynamic_expression_json() {
    auto guard =
        ir::make_type_guard("v", ir::make_ref("state::n"),
                            ir::make_binary("==", ir::make_unary("typeof", ir::make_ref("v")),
                                            ir::make_literal("number")));
    const std::string guard_json = ir::to_text(ir::expr_to_json(guard.get()));
    check(guard_json.find("\"kind\": \"typeGuard\"") != std::string::npos &&
              guard_json.find("\"param\": \"v\"") != std::string::npos &&
              guard_json.find("\"predicate\"") != std::string::npos,
          "the IR JSON writes the typeGuard shape");
    auto cast = ir::make_check_cast("tuple<int,string>", ir::make_ref("state::n"));
    const std::string cast_json = ir::to_text(ir::expr_to_json(cast.get()));
    check(cast_json.find("\"kind\": \"checkCast\"") != std::string::npos &&
              cast_json.find("\"type\": \"tuple<int,string>\"") != std::string::npos,
          "the IR JSON writes the checkCast shape");

    auto unary = ir::make_unary("typeof", ir::make_ref("state::n"));
    check(ir::to_text(ir::expr_to_json(unary.get())).find("\"op\": \"typeof\"") !=
              std::string::npos,
          "the IR JSON writes the typeof unary");
    std::vector<ir::ExprPtr> args;
    args.push_back(ir::make_ref("state::rows"));
    auto is_array = ir::make_call("isArray", std::move(args));
    check(ir::to_text(ir::expr_to_json(is_array.get())).find("\"kind\": \"call\"") !=
              std::string::npos,
          "the IR JSON writes the isArray call");
}

void test_dynamic_features_field() {
    ir::IrModule module = make_valid_module();
    check(ir::write_ir_json(module).find("\"dynamicFeatures\"") == std::string::npos,
          "a module with no dynamic feature omits the additive field");
    module.dynamic_features = {"array-is-array", "cast", "unknown"};
    const std::string json = ir::write_ir_json(module);
    check(json.find("\"dynamicFeatures\": [\n    \"array-is-array\",\n    \"cast\",\n    "
                    "\"unknown\"\n  ]") != std::string::npos,
          "the IR JSON writes the dynamicFeatures list in order");
    check(codes_of(module).empty(), "dynamicFeatures does not affect validation");
}

} // namespace

int main() {
    test_dynamic_expressions_validate();
    test_dynamic_expression_json();
    test_dynamic_features_field();
    return finish("ir_dynamic");
}
