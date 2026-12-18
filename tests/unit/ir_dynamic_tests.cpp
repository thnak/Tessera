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

void test_function_value_ir() {
    expect(
        "a lambda binds its parameters over its body",
        [](ir::IrModule& m) {
            handler_value(m).value = ir::make_lambda(
                {"x"}, ir::make_binary("+", ir::make_ref("x"), ir::make_literal(1)));
        },
        "");
    expect(
        "a lambda rejects a duplicate parameter",
        [](ir::IrModule& m) {
            handler_value(m).value = ir::make_lambda({"x", "x"}, ir::make_ref("x"));
        },
        kMalformed);
    expect(
        "an invoke validates its callee and arguments",
        [](ir::IrModule& m) {
            std::vector<ir::ExprPtr> call_args;
            call_args.push_back(ir::make_literal(2));
            handler_value(m).value =
                ir::make_invoke(ir::make_lambda({}, ir::make_literal(1)), std::move(call_args));
        },
        "");
    expect(
        "an invoke needs a callee operand",
        [](ir::IrModule& m) { handler_value(m).value = ir::make_invoke(nullptr, {}); }, kMalformed);
    expect(
        "a component reference must resolve",
        [](ir::IrModule& m) { handler_value(m).value = ir::make_component_ref("comp::Missing"); },
        kUnresolved);
    expect(
        "an element value needs a node template",
        [](ir::IrModule& m) { handler_value(m).value = ir::make_element(nullptr); }, kMalformed);
    expect(
        "a Dynamic node needs its expression",
        [](ir::IrModule& m) {
            ir::Node dynamic;
            dynamic.kind = ir::NodeKind::Dynamic;
            dynamic.id = "node::99";
            dynamic.ui_id = "99";
            dynamic.source = span(910, 1, 1, 1, 1, 2);
            list(m).root.children.push_back(std::move(dynamic));
        },
        kMalformed);
    expect(
        "a Dynamic node carries a literal expression as a valid child",
        [](ir::IrModule& m) {
            ir::Node dynamic;
            dynamic.kind = ir::NodeKind::Dynamic;
            dynamic.id = "node::99";
            dynamic.ui_id = "99";
            dynamic.source = span(910, 1, 1, 1, 1, 2);
            dynamic.dynamic_expr = ir::make_literal(1);
            list(m).root.children.push_back(std::move(dynamic));
        },
        "");

    auto lambda = ir::make_lambda({"x"}, ir::make_ref("x"));
    lambda->id = "f";
    const std::string lambda_json = ir::to_text(ir::expr_to_json(lambda.get()));
    check(lambda_json.find("\"kind\": \"lambda\"") != std::string::npos &&
              lambda_json.find("\"name\": \"f\"") != std::string::npos &&
              lambda_json.find("\"params\"") != std::string::npos &&
              lambda_json.find("\"body\"") != std::string::npos,
          "the IR JSON writes the lambda shape");
    std::vector<ir::ExprPtr> invoke_args;
    invoke_args.push_back(ir::make_literal(1));
    auto invoke = ir::make_invoke(ir::make_component_ref("comp::List"), std::move(invoke_args));
    const std::string invoke_json = ir::to_text(ir::expr_to_json(invoke.get()));
    check(invoke_json.find("\"kind\": \"invoke\"") != std::string::npos &&
              invoke_json.find("\"callee\"") != std::string::npos &&
              invoke_json.find("\"args\"") != std::string::npos,
          "the IR JSON writes the invoke shape");
    auto node = std::make_shared<ir::Node>();
    node->kind = ir::NodeKind::Text;
    node->id = "node::9";
    node->ui_id = "9";
    auto element = ir::make_element(node);
    const std::string element_json = ir::to_text(ir::expr_to_json(element.get()));
    check(element_json.find("\"kind\": \"element\"") != std::string::npos &&
              element_json.find("\"element\"") != std::string::npos,
          "the IR JSON writes the element template");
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
    test_function_value_ir();
    test_dynamic_features_field();
    return finish("ir_dynamic");
}
