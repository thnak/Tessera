// SPDX-License-Identifier: MIT

// Issue #1887 slice 5: the numeric warnings of the TSX level. Each rule has positive cases (the
// warning fires with its fix in the message) and negative cases (same-type arithmetic, explicit
// conversions and unknown operand types stay silent).

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/lowering/numeric_warnings.hpp"

#include <string>
#include <utility>
#include <vector>

namespace {

using namespace lowering_module_test;

const char* const kState = "  const [u, setU] = useState<uint32_t>(1);\n"
                           "  const [v, setV] = useState<uint32_t>(2);\n"
                           "  const [i, setI] = useState<int>(3);\n"
                           "  const [j, setJ] = useState<int>(4);\n"
                           "  const [b, setB] = useState<int8_t>(5);\n"
                           "  const [w, setW] = useState<uint8_t>(6);\n"
                           "  const [x, setX] = useState<uint8_t>(7);\n"
                           "  const [big, setBig] = useState<int64_t>(8);\n"
                           "  const [d, setD] = useState<double>(0.5);\n"
                           "  const [e, setE] = useState<double>(0.25);\n"
                           "  const [f, setF] = useState<float>(0.5);\n";

std::vector<lowering::LoweringWarning> run(const std::string& jsx) {
    const std::string text = std::string("import { useState } from \"tessera\";\n") +
                             "export function C() {\n" + kState + "  return <View>" + jsx +
                             "<Text>{u}{v}{i}{j}{b}{w}{x}{big}{d}{e}{f}</Text></View>;\n}\n";
    Project project;
    project.add(parse_file("ui/c.tsx", text));
    const lowering::ModuleLoweringResult result = project.lower("num");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return {};
    }
    return lowering::numeric_warnings(*result);
}

std::string codes_of(const std::string& jsx) {
    std::string codes;
    for (const lowering::LoweringWarning& warning : run(jsx)) {
        codes += std::string(warning.diagnostic.code) + ";";
    }
    return codes;
}

std::string value(const std::string& expression) {
    return "<Text>{" + expression + "}</Text>";
}

std::string handler(const std::string& body) {
    return "<Button onClick={() => " + body + "}>go</Button>";
}

void test_sign_mix() {
    check_eq(codes_of(value("u + i")), "TESSERA_NUM_SIGN_MIX;", "uint32_t + int warns");
    check_eq(codes_of(value("i * u")), "TESSERA_NUM_SIGN_MIX;", "int * uint32_t warns");
    check_eq(codes_of(value("u < i ? 1 : 0")), "TESSERA_NUM_SIGN_MIX;", "uint32_t < int warns");
    check_eq(codes_of(value("b + u")), "TESSERA_NUM_SIGN_MIX;", "int8_t + uint32_t warns");
    const auto warnings = run(value("u + i"));
    check(!warnings.empty() && warnings[0].diagnostic.message.find("int") != std::string::npos &&
              warnings[0].diagnostic.suggestion.find("cast") != std::string::npos,
          "the message names the types and the suggestion names the fix");
    check_eq(codes_of(value("u + v")), "", "same signedness is silent");
    check_eq(codes_of(value("i + j")), "", "int + int is silent");
    check_eq(codes_of(value("u + 1")), "", "a non-negative literal is not a mix");
    check_eq(codes_of(value("i + w")), "", "uint8_t promotes to int: no mix");
    check_eq(codes_of(value("big + u")), "", "int64_t holds every uint32_t: no mix");
}

void test_narrowing() {
    check_eq(codes_of(handler("setF(d)")), "TESSERA_NUM_NARROWING;", "double -> float warns");
    check_eq(codes_of(handler("setI(d)")), "TESSERA_NUM_NARROWING;", "double -> int warns");
    check_eq(codes_of(handler("setI(big)")), "TESSERA_NUM_NARROWING;", "int64_t -> int warns");
    check_eq(codes_of(handler("setB(i)")), "TESSERA_NUM_NARROWING;", "int -> int8_t warns");
    check_eq(codes_of(handler("setB(b + 1)")), "TESSERA_NUM_NARROWING;",
             "int8_t + 1 is an int in C++, so storing it narrows");
    const auto warnings = run(handler("setF(d)"));
    check(!warnings.empty() &&
              warnings[0].diagnostic.suggestion.find("float(x)") != std::string::npos,
          "the suggestion names the cast form");
    check_eq(codes_of(handler("setD(f)")), "", "float -> double widens silently");
    check_eq(codes_of(handler("setBig(i)")), "", "int -> int64_t widens silently");
    check_eq(codes_of(handler("setF(f * 0.5)")), "", "a literal adapts to the float operand");
    check_eq(codes_of(handler("setF(0.5)")), "", "a literal alone is the range check's business");
    check_eq(codes_of(handler("setI(toInt(d))")), "", "toInt is the explicit conversion");
    check_eq(codes_of(handler("setI(j)")), "", "same type is silent");
}

void test_unsigned_wrap() {
    check_eq(codes_of(value("u - v")), "TESSERA_NUM_UNSIGNED_WRAP;", "uint32_t - uint32_t warns");
    check_eq(codes_of(value("u - 1")), "TESSERA_NUM_UNSIGNED_WRAP;", "u - 1 warns");
    check_eq(codes_of(value("i - 1")), "", "signed subtraction is silent");
    check_eq(codes_of(value("w - x")), "", "uint8_t - uint8_t promotes to int and cannot wrap");
    check_eq(codes_of(value("u + v")), "", "unsigned addition is silent");
}

void test_float_compares() {
    check_eq(codes_of(value("d === e ? 1 : 0")), "TESSERA_NUM_FLOAT_EQUALITY;",
             "double == double warns");
    check_eq(codes_of(value("f !== d ? 1 : 0")), "TESSERA_NUM_FLOAT_EQUALITY;",
             "float != double warns");
    check_eq(codes_of(value("d === i ? 1 : 0")), "TESSERA_NUM_FLOAT_INT_COMPARE;",
             "double == int warns");
    const auto warnings = run(value("d === e ? 1 : 0"));
    check(!warnings.empty() &&
              warnings[0].diagnostic.suggestion.find("tolerance") != std::string::npos,
          "the equality suggestion names a tolerance");
    check_eq(codes_of(value("d < e ? 1 : 0")), "", "an ordering comparison is silent");
    check_eq(codes_of(value("i === j ? 1 : 0")), "", "int == int is silent");
    check_eq(codes_of(value("d < i ? 1 : 0")), "", "ordering a float with an int is silent");
}

void test_component_prop_narrowing() {
    const std::string text =
        "import { useState } from \"tessera\";\n"
        "export function Child({ n }: { n: int }) { return <Text>{n}</Text>; }\n"
        "export function Parent() {\n"
        "  const [d, setD] = useState<double>(0.5);\n"
        "  return <Child n={d} />;\n}\n";
    Project project;
    project.add(parse_file("ui/p.tsx", text));
    const lowering::ModuleLoweringResult result = project.lower("num");
    check(result.has_value(), "the prop fixture lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const auto warnings = lowering::numeric_warnings(*result);
    check(warnings.size() == 1 && warnings[0].diagnostic.code == "TESSERA_NUM_NARROWING",
          "a double passed to an int prop narrows");
}

// A hand built module: the functional cast form is an `int8_t(x)` call, which silences the
// narrowing warning for its expression (and says nothing about the rule being reachable from TSX
// yet), and a float used as a list index warns.
void test_ir_level() {
    namespace ir = tessera::compiler::ir;
    lowering::LoweredModule module;
    ir::Component component;
    component.id = "component::C";
    component.name = "C";
    component.state.push_back(
        ir::State{"state::n", "n", "int8_t", ir::make_literal(std::int64_t{0})});
    component.state.push_back(ir::State{"state::d", "d", "double", ir::make_literal(0.5)});
    component.state.push_back(ir::State{"state::rows", "rows", "list<int>", nullptr});
    ir::Handler handler;
    handler.id = "handler::1";
    std::vector<ir::ExprPtr> cast_args;
    cast_args.push_back(ir::make_ref("state::d"));
    handler.actions.push_back(ir::Action{ir::ActionKind::Set, "state::n",
                                         ir::make_call("int8_t", std::move(cast_args)), true});
    handler.actions.push_back(
        ir::Action{ir::ActionKind::Set, "state::n", ir::make_ref("state::d"), true});
    component.handlers.push_back(std::move(handler));
    component.root.kind = ir::NodeKind::Text;
    component.root.text = ir::make_list_index(ir::make_ref("state::rows"), ir::make_ref("state::d"),
                                              ir::make_literal(std::int64_t{0}));
    // An operand the declared types do not know never warns, whatever the other side is.
    ir::Node unknown;
    unknown.kind = ir::NodeKind::Text;
    unknown.text = ir::make_binary("-", ir::make_ref("state::u"), ir::make_ref("mystery"));
    component.root.children.push_back(std::move(unknown));
    component.state.push_back(
        ir::State{"state::u", "u", "uint32_t", ir::make_literal(std::int64_t{0})});
    module.components.push_back(std::move(component));
    const auto warnings = lowering::numeric_warnings(module);
    std::string codes;
    for (const lowering::LoweringWarning& warning : warnings) {
        codes += std::string(warning.diagnostic.code) + ";";
    }
    check_eq(codes, "TESSERA_NUM_NARROWING;TESSERA_NUM_FLOAT_INDEX;",
             "the cast set is silent, the plain set narrows, and a double index warns");
}

} // namespace

int main() {
    test_sign_mix();
    test_narrowing();
    test_unsigned_wrap();
    test_float_compares();
    test_component_prop_narrowing();
    test_ir_level();
    return finish("lowering numeric warnings tests");
}
