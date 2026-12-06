// SPDX-License-Identifier: MIT

// The build-time library component IR writer (`tessera_codegen --emit-library-cpp`, issue #70)
// encodes IR expressions back into C++ source. Every `ir::make_*` constructor it calls has its own
// arity: `make_binary`/`make_unary`/`make_conditional` take individual `ExprPtr` arguments while
// `make_call`/`make_array` take a container. Getting that wrong still produces text that looks
// plausible, so it is only caught when the generated translation unit is compiled (issue #1378).
//
// This test pins the emitted spelling for each expression kind and, for the container/operand
// distinction, compiles nothing: it asserts the exact argument shape the constructors require.
// It also runs the original #1378 repro end to end: a library TSX source with a top-level
// conditional prop goes through the real parser, analysis, lowering and writer, and the emitted
// unit must be written (not silently truncated) with the conditional spelled correctly.

#include "emit_library_components.hpp"
#include "ir_test_util.hpp"
#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/node.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace {

using namespace ir_test;
namespace ir = tessera::compiler::ir;

// The reason the last rejected emit gave, so the rejection test can name it.
std::string last_error;

std::string emit_one(ir::Node root, bool& ok) {
    ir::IrModule module;
    module.name = "library";
    ir::Component component;
    component.id = "comp::Probe";
    component.component_id = "cmp_0000000000000001";
    component.name = "Probe";
    component.source = ir::SourceSpan{"packages/tessera-ui/Probe.tsx", 0, 1, 1, 1, 1, 2};
    component.root = std::move(root);
    module.components.push_back(std::move(component));

    const std::filesystem::path out =
        std::filesystem::temp_directory_path() / "tessera_library_emit_probe.cpp";
    last_error.clear();
    ok = tessera::compiler::codegen::cli::emit_library_components_cpp(module, out.string(),
                                                                      last_error);
    if (!ok) {
        return {};
    }
    std::ifstream in(out, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    std::error_code ignored;
    std::filesystem::remove(out, ignored);
    return text;
}

ir::Node probe_node() {
    ir::Node node;
    node.kind = ir::NodeKind::Text;
    node.id = "node::1";
    node.ui_id = "1";
    node.source = ir::SourceSpan{"packages/tessera-ui/Probe.tsx", 0, 1, 1, 1, 1, 2};
    return node;
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

// The bug of #1378: `make_binary(op, operands)` where the second parameter is one `ExprPtr`.
void test_binary_prop_is_not_an_operand_vector() {
    ir::Node node = probe_node();
    node.props.emplace("aria-invalid", ir::make_binary("!=", ir::make_ref("prop::error"),
                                                       ir::make_literal(std::string(""))));
    bool ok = false;
    const std::string text = emit_one(std::move(node), ok);
    check(ok, "a binary prop emits");
    check(contains(text, R"(node.props.emplace("aria-invalid", ir::make_binary("!=", )"),
          "the binary prop keeps its constructor and operator");
    check(contains(text, R"(ir::make_binary("!=", ir::make_ref("prop::error"), )"),
          "the left operand is passed as its own argument, not inside an operand vector");
    check(!contains(text, R"(ir::make_binary("!=", [] { std::vector<ir::ExprPtr> items;)"),
          "the operands are not collected into a vector for a constructor that takes two pointers");
}

void test_unary_prop_is_a_single_operand() {
    ir::Node node = probe_node();
    node.props.emplace("aria-busy", ir::make_unary("!", ir::make_ref("prop::busy")));
    bool ok = false;
    const std::string text = emit_one(std::move(node), ok);
    check(ok, "a unary prop emits");
    check(contains(text, R"(ir::make_unary("!", ir::make_ref("prop::busy")))"),
          "the unary operand is one argument");
}

void test_conditional_prop_is_three_operands() {
    ir::Node node = probe_node();
    node.props.emplace("aria-live", ir::make_conditional(ir::make_ref("prop::live"),
                                                         ir::make_literal(std::string("polite")),
                                                         ir::make_literal(std::string("off"))));
    bool ok = false;
    const std::string text = emit_one(std::move(node), ok);
    check(ok, "a conditional prop emits");
    check(contains(text, R"(ir::make_conditional(ir::make_ref("prop::live"), )"),
          "the test operand is the first of three arguments");
    check(contains(
              text,
              R"(ir::make_literal(std::string("polite")), ir::make_literal(std::string("off"))))"),
          "the taken and untaken values follow as their own arguments");
}

// The kinds that *do* take a container keep their vector form.
void test_call_and_array_keep_their_vector_form() {
    ir::Node call_node = probe_node();
    ir::ExprPtr call = ir::make_call("format", {});
    call->operands.push_back(ir::make_ref("prop::name"));
    call_node.props.emplace("aria-valuetext", std::move(call));
    bool ok = false;
    const std::string call_text = emit_one(std::move(call_node), ok);
    check(ok, "a call prop emits");
    check(contains(call_text, R"(ir::make_call("format", [] { std::vector<ir::ExprPtr> items;)"),
          "a call still takes its argument vector");

    ir::Node array_node = probe_node();
    std::vector<ir::ExprPtr> elements;
    elements.push_back(ir::make_literal(std::string("a")));
    array_node.props.emplace("aria-description", ir::make_array(std::move(elements)));
    const std::string array_text = emit_one(std::move(array_node), ok);
    check(ok, "an array prop emits");
    check(contains(array_text, "ir::make_array([] { std::vector<ir::ExprPtr> items;"),
          "an array still takes its element vector");
}

// A malformed binary is rejected with a message naming the expression, never emitted half-formed.
void test_malformed_binary_is_rejected() {
    ir::Node node = probe_node();
    ir::ExprPtr binary =
        ir::make_binary("!=", ir::make_ref("prop::error"), ir::make_literal(std::string("")));
    binary->operands.pop_back(); // one operand: no longer a binary
    node.props.emplace("aria-invalid", std::move(binary));
    bool ok = true;
    const std::string text = emit_one(std::move(node), ok);
    check(!ok, "a binary with one operand is rejected");
    check(text.empty(), "nothing is written for a rejected expression");
    check(last_error.find("prop `aria-invalid` of `node::1`") != std::string::npos &&
              last_error.find("a binary expression needs two operands") != std::string::npos,
          "the caller receives the reason, not an empty message");
}

// The issue's original repro, end to end: a library TSX source whose `Text` prop is a top-level
// conditional lowers and emits, and the generated unit spells the conditional with its three
// operands. Before the fix the writer emitted `make_binary(op, <vector>)`, so the unit did not
// compile; here the emitted text names `make_conditional` with three separate arguments.
void test_a_conditional_prop_survives_the_real_pipeline() {
    constexpr std::string_view kSource =
        "type Props = {\n"
        "  label: string;\n"
        "  error: string;\n"
        "};\n"
        "export function Probe({ label, error }: Props): Node {\n"
        "  return <View className=\"probe\">\n"
        "    <Text aria-live={error !== \"\" ? \"polite\" : \"off\"}>"
        "{label}</Text>\n"
        "  </View>;\n"
        "}\n";
    auto fixture =
        lowering_module_test::parse_file("packages/tessera-ui/Probe.tsx", std::string(kSource));
    if (!fixture) {
        check(false, "the probe source parses and analyses");
        return;
    }
    auto lowered = tessera::compiler::lowering::lower_module(fixture->module_source(), "library");
    check(lowered.has_value(), "the probe source lowers");
    if (!lowered) {
        return;
    }
    last_error.clear();
    const std::filesystem::path out =
        std::filesystem::temp_directory_path() / "tessera_library_emit_pipeline.cpp";
    ir::IrModule module;
    module.name = lowered->name;
    for (ir::Component& component : lowered->components) {
        module.components.push_back(std::move(component));
    }
    check(tessera::compiler::ids::assign_library_identity(module).has_value(),
          "the pipeline module stamps its library identity");
    const bool emitted = tessera::compiler::codegen::cli::emit_library_components_cpp(
        module, out.string(), last_error);
    check(emitted, emitted ? "" : "the pipeline emit succeeds: " + last_error);
    if (!emitted) {
        return;
    }
    std::ifstream in(out, std::ios::binary);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    std::error_code ignored;
    std::filesystem::remove(out, ignored);

    check(contains(text, R"(node.props.emplace("aria-live", ir::make_conditional()"),
          "the conditional prop emits as a conditional");
    check(contains(text, R"(ir::make_binary("!=", ir::make_ref("prop::error"), )"),
          "the test operand spells its binary comparison with two separate arguments");
    check(contains(
              text,
              R"(ir::make_literal(std::string("polite")), ir::make_literal(std::string("off"))))"),
          "the taken and untaken values follow as their own arguments");
    check(!contains(text, R"(ir::make_binary("!=", [] { std::vector<ir::ExprPtr> items;)"),
          "the binary is not spelled with an operand vector");
}

} // namespace

int main() {
    test_binary_prop_is_not_an_operand_vector();
    test_unary_prop_is_a_single_operand();
    test_conditional_prop_is_three_operands();
    test_call_and_array_keep_their_vector_form();
    test_malformed_binary_is_rejected();
    test_a_conditional_prop_survives_the_real_pipeline();
    return finish("library emit tests");
}
