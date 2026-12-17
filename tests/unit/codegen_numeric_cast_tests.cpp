// SPDX-License-Identifier: MIT
//
// The explicit numeric conversions (#1887 slice 5a): `int32_t(x)`, `uint8_t(x)`, `float(x)`,
// `double(x)` ... a call named after the target type with one numeric argument. One TSX source
// lowers to the IR call of that name, validates, and generates `static_cast<cpp type>(operand)`;
// the evaluator wraps integers modulo 2^N, truncates a float toward zero, rounds `float(x)` to
// binary32, and reports (never guesses) what C++ leaves undefined or the evaluator cannot hold.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace lowering_module_test;
namespace eval = tessera::compiler::eval;
namespace codegen = tessera::compiler::codegen;

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

const std::string kPage = "import { View, Text } from \"tessera\";\n"
                          "type Props = { big: int; ratio: double; label: string };\n"
                          "function Page(props: Props) {\n"
                          "  return <View>\n"
                          "    <Text>{`${int8_t(props.big)}`}</Text>\n"
                          "    <Text>{`${uint16_t(props.ratio)}`}</Text>\n"
                          "    <Text>{`${float(props.big)}`}</Text>\n"
                          "    <Text>{`${double(props.big)}`}</Text>\n"
                          "  </View>;\n"
                          "}\n";

ir::IrModule module_of(lowering::LoweredModule& lowered) {
    ir::IrModule module;
    module.name = lowered.name;
    module.components = std::move(lowered.components);
    return module;
}

void test_tsx_lowers_validates_and_generates() {
    const auto fixture = parse_file("ui/Page.tsx", kPage);
    auto lowered = lowering::lower_module(fixture->module_source(), "demo");
    check(lowered.has_value(), "conversions lower: " + first_message(lowered));
    if (!lowered) {
        return;
    }
    const ir::Component* page = find_component(*lowered, "Page");
    check(page != nullptr, "the Page component is present");
    if (page == nullptr) {
        return;
    }
    const std::string json = describe_component(*page);
    check(contains(json, "\"callee\": \"int8_t\""), "int8_t(...) is the IR call int8_t: " + json);
    check(contains(json, "\"callee\": \"uint16_t\"") && contains(json, "\"callee\": \"float\"") &&
              contains(json, "\"callee\": \"double\""),
          "every written conversion is its own call");
    const ir::IrModule module = module_of(*lowered);
    std::string problems;
    for (const ir::IrDiagnostic& diagnostic : ir::validate(module)) {
        if (diagnostic.code == "TESSERA_IR_MISSING_ID") { // ids are assigned by the driver
            continue;
        }
        problems += diagnostic.code + ": " + diagnostic.message + "; ";
    }
    check(problems.empty(), "the lowered conversions validate: " + problems);

    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the conversions generate");
    if (!generated) {
        return;
    }
    std::string header;
    for (const codegen::GeneratedFile& file : *generated) {
        if (file.path.size() >= 6 && file.path.substr(file.path.size() - 6) == ".g.hpp") {
            header = file.text;
        }
    }
    check(contains(header, "static_cast<std::int8_t>(prop_big_)"), "int8_t(x) is a static_cast");
    check(contains(header, "static_cast<std::uint16_t>(prop_ratio_)"),
          "uint16_t(x) of a double is a static_cast");
    check(contains(header, "static_cast<float>(prop_big_)"), "float(x) is a static_cast<float>");
    check(contains(header, "static_cast<double>(prop_big_)"), "double(x) is a static_cast<double>");
}

void test_lowering_diagnostics() {
    struct Case {
        const char* expression;
        const char* code;
        const char* fragment;
    };
    const Case cases[] = {
        {"int32_t()", "TESSERA_IR_MALFORMED", "exactly one numeric argument, got 0"},
        {"int32_t(props.big, 2)", "TESSERA_IR_MALFORMED", "exactly one numeric argument, got 2"},
        {"int32_t(\"7\")", "TESSERA_IR_UNSUPPORTED", "not a number"},
        {"double(true)", "TESSERA_IR_UNSUPPORTED", "not a number"},
        {"uint8_t(props.label)", "TESSERA_IR_UNSUPPORTED", "got `string`"},
    };
    for (const Case& test : cases) {
        const std::string source = "import { View, Text } from \"tessera\";\n"
                                   "type Props = { big: int; label: string };\n"
                                   "function Page(props: Props) {\n  return <View><Text>{`${" +
                                   std::string(test.expression) + "}`}</Text></View>;\n}\n";
        const auto fixture = parse_file("ui/Bad.tsx", source);
        const auto lowered = lowering::lower_module(fixture->module_source(), "demo");
        check(!lowered.has_value(), std::string(test.expression) + " is rejected");
        check_eq(first_code(lowered), std::string(test.code),
                 std::string(test.expression) + " code");
        check(contains(first_message(lowered), test.fragment),
              std::string(test.expression) + " message: " + first_message(lowered));
    }
}

void test_validator_rules() {
    const auto codes_of = [](ir::ExprPtr call) {
        ir::IrModule module;
        module.name = "m";
        ir::Component component;
        component.id = "comp::C";
        component.component_id = "1";
        component.name = "C";
        component.root.kind = ir::NodeKind::Text;
        component.root.id = "node::1";
        component.root.ui_id = "1";
        component.root.text = std::move(call);
        module.components.push_back(std::move(component));
        std::string codes;
        for (const ir::IrDiagnostic& diagnostic : ir::validate(module)) {
            if (diagnostic.code != "TESSERA_IR_MISSING_ID") {
                codes += diagnostic.code + ";";
            }
        }
        return codes;
    };
    const auto call_of = [](std::string name, std::vector<ir::ExprPtr> args) {
        return ir::make_call(std::move(name), std::move(args));
    };
    std::vector<ir::ExprPtr> none;
    check(contains(codes_of(call_of("int32_t", std::move(none))), "TESSERA_IR_MALFORMED"),
          "a conversion with no operand is malformed");
    std::vector<ir::ExprPtr> two;
    two.push_back(ir::make_literal(std::int64_t{1}));
    two.push_back(ir::make_literal(std::int64_t{2}));
    check(contains(codes_of(call_of("double", std::move(two))), "TESSERA_IR_MALFORMED"),
          "a conversion with two operands is malformed");
    std::vector<ir::ExprPtr> text;
    text.push_back(ir::make_literal(std::string("7")));
    check(contains(codes_of(call_of("uint8_t", std::move(text))), "TESSERA_IR_TYPE"),
          "a string literal operand is not numeric");
    std::vector<ir::ExprPtr> number;
    number.push_back(ir::make_literal(std::int64_t{7}));
    const std::string accepted = codes_of(call_of("uint8_t", std::move(number)));
    check(!contains(accepted, "TESSERA_IR_TYPE") && !contains(accepted, "TESSERA_IR_UNSUPPORTED") &&
              !contains(accepted, "unsupported"),
          "a numeric operand raises no conversion diagnostic: " + accepted);
}

// The evaluated result of `name(argument)` as text: the int, the double (shortest text), or the
// error code.
std::string run(std::string_view name, eval::Value argument) {
    std::vector<ir::ExprPtr> args;
    if (const std::int32_t* integer = argument.as_int()) {
        args.push_back(ir::make_literal(std::int64_t{*integer}));
    } else {
        args.push_back(ir::make_literal(argument.number()));
    }
    ir::ExprPtr call = ir::make_call(std::string(name), std::move(args));
    eval::Evaluator evaluator;
    const auto result = evaluator.evaluate(*call, {});
    if (!result) {
        return result.error().code;
    }
    if (const std::int32_t* integer = result->as_int()) {
        return "int " + std::to_string(*integer);
    }
    return "float " + std::to_string(result->number());
}

void test_evaluator_integer_wrap_and_truncation() {
    using V = eval::Value;
    check_eq(run("int8_t", V::of_int(300)), std::string("int 44"), "int8_t(300) wraps to 44");
    check_eq(run("int8_t", V::of_int(200)), std::string("int -56"), "int8_t(200) wraps to -56");
    check_eq(run("uint8_t", V::of_int(-1)), std::string("int 255"), "uint8_t(-1) is 255");
    check_eq(run("uint16_t", V::of_int(70000)), std::string("int 4464"), "uint16_t(70000)");
    check_eq(run("int16_t", V::of_int(40000)), std::string("int -25536"), "int16_t(40000)");
    check_eq(run("int32_t", V::of_int(-7)), std::string("int -7"), "int32_t is the identity");
    check_eq(run("int", V::of_float(2.9)), std::string("int 2"), "int(2.9) truncates");
    check_eq(run("int", V::of_float(-2.9)), std::string("int -2"), "int(-2.9) truncates to zero");
    check_eq(run("int8_t", V::of_float(127.9)), std::string("int 127"), "int8_t(127.9)");
    check_eq(run("uint8_t", V::of_float(-0.5)), std::string("int 0"), "uint8_t(-0.5) is 0");
    check_eq(run("int8_t", V::of_float(128.0)), std::string("TESSERA_IR_EVAL_CONVERSION"),
             "an out-of-range float is reported, not saturated");
    check_eq(run("int", V::of_float(std::nan(""))), std::string("TESSERA_IR_EVAL_CONVERSION"),
             "NaN to an integer is reported");
    check_eq(run("int", V::of_float(3e9)), std::string("TESSERA_IR_EVAL_CONVERSION"),
             "a float past int is reported");
}

void test_evaluator_floating_and_wide() {
    using V = eval::Value;
    check_eq(run("double", V::of_int(3)), std::string("float 3.000000"), "double(3)");
    check_eq(run("float", V::of_int(16777217)), std::string("float 16777216.000000"),
             "float(16777217) rounds to binary32");
    const double narrowed = static_cast<double>(0.1F);
    check_eq(run("float", V::of_float(0.1)), "float " + std::to_string(narrowed),
             "float(0.1) is the binary32 value");
    for (const char* wide : {"uint32_t", "int64_t", "uint64_t"}) {
        check_eq(run(wide, V::of_int(5)), std::string("TESSERA_IR_EVAL_UNREPRESENTABLE"),
                 std::string(wide) + " has no evaluator value");
    }
    ir::ExprPtr none = ir::make_call("int8_t", {});
    eval::Evaluator evaluator;
    const auto missing = evaluator.evaluate(*none, {});
    check(!missing && missing.error().code == "TESSERA_IR_EVAL_ARITY",
          "no argument is an arity error");
    std::vector<ir::ExprPtr> text;
    text.push_back(ir::make_literal(std::string("1")));
    ir::ExprPtr bad = ir::make_call("int8_t", std::move(text));
    const auto typed = evaluator.evaluate(*bad, {});
    check(!typed && typed.error().code == "TESSERA_IR_EVAL_TYPE", "a string is a type error");
}

// The evaluator is the reference for generated C++: wherever the conversion is defined, the
// evaluator and the C++ `static_cast` the generated code uses give the same number.
void test_matches_static_cast() {
    const std::int32_t ints[] = {0,
                                 1,
                                 -1,
                                 127,
                                 128,
                                 255,
                                 256,
                                 -128,
                                 -129,
                                 32767,
                                 32768,
                                 65535,
                                 65536,
                                 100000,
                                 std::numeric_limits<std::int32_t>::min(),
                                 std::numeric_limits<std::int32_t>::max()};
    for (const std::int32_t value : ints) {
        const auto v = eval::Value::of_int(value);
        check_eq(run("int8_t", v), "int " + std::to_string(static_cast<std::int8_t>(value)),
                 "int8_t agrees with C++ for " + std::to_string(value));
        check_eq(run("uint8_t", v), "int " + std::to_string(static_cast<std::uint8_t>(value)),
                 "uint8_t agrees with C++ for " + std::to_string(value));
        check_eq(run("int16_t", v), "int " + std::to_string(static_cast<std::int16_t>(value)),
                 "int16_t agrees with C++ for " + std::to_string(value));
        check_eq(run("uint16_t", v), "int " + std::to_string(static_cast<std::uint16_t>(value)),
                 "uint16_t agrees with C++ for " + std::to_string(value));
    }
    const double reals[] = {0.0, 0.4, 0.5, 1.5, -1.5, 99.99, -99.99, 126.5, 200.9, 255.2, 30000.7};
    for (const double value : reals) {
        const auto v = eval::Value::of_float(value);
        check_eq(run("int", v), "int " + std::to_string(static_cast<std::int32_t>(value)),
                 "int agrees with C++ for " + std::to_string(value));
        if (value >= -128.0 && value < 128.0) {
            check_eq(run("int8_t", v), "int " + std::to_string(static_cast<std::int8_t>(value)),
                     "int8_t agrees with C++ for " + std::to_string(value));
        }
        if (value >= 0.0 && value < 256.0) {
            check_eq(run("uint8_t", v), "int " + std::to_string(static_cast<std::uint8_t>(value)),
                     "uint8_t agrees with C++ for " + std::to_string(value));
        }
    }
}

} // namespace

int main() {
    test_tsx_lowers_validates_and_generates();
    test_lowering_diagnostics();
    test_validator_rules();
    test_evaluator_integer_wrap_and_truncation();
    test_evaluator_floating_and_wide();
    test_matches_static_cast();
    return finish("codegen numeric cast tests");
}
