// SPDX-License-Identifier: MIT
//
// ADR-100: `e.stopPropagation()` in an inline handler lowers to the additive IR action
// `stopPropagation`, validates, runs as a no-op in the evaluator, and generates a handler that
// records the request plus an adapter that ends the scene dispatch. A guarded or `if`-nested call
// keeps its condition, and a call on anything but the event parameter is rejected.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/validate.hpp"

namespace {

using namespace lowering_module_test;

constexpr std::string_view kSource =
    "export function Row() {\n"
    "  const [picked, setPicked] = useState<int>(0);\n"
    "  const [locked, setLocked] = useState<bool>(false);\n"
    "  return (\n"
    "    <View>\n"
    "      <Button onClick={(e) => { e.stopPropagation(); setPicked(1); "
    "}}><Text>A</Text></Button>\n"
    "      <Button onClick={(e) => { if (locked) { e.stopPropagation(); } else { setPicked(2); } "
    "}}>\n"
    "        <Text>B</Text></Button>\n"
    "      <Button onClick={() => setPicked(3)}><Text>C</Text></Button>\n"
    "      <Text>{picked}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

std::optional<ir::IrModule> lower_row(std::string_view source) {
    Project project;
    project.add(parse_file("ui/Row.tsx", std::string(source)));
    auto result = project.lower("stop");
    check(result.has_value(), "the component lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = std::move(result->name);
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    module.stylesheets = std::move(result->stylesheets);
    module.types = std::move(result->types);
    check(tessera::compiler::ids::assign_identity(module, "stop").has_value(), "identity");
    return module;
}

bool has_stop(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::StopPropagation || has_stop(action.then_actions) ||
            has_stop(action.else_actions)) {
            return true;
        }
    }
    return false;
}

void test_lowering_and_validation() {
    auto module = lower_row(kSource);
    if (!module) {
        return;
    }
    std::string codes;
    for (const auto& diagnostic : ir::validate(*module)) {
        codes += diagnostic.code + ";";
    }
    check_eq(codes, "", "the module validates");
    const ir::Component& row = module->components.front();
    int stopping = 0;
    for (const ir::Handler& handler : row.handlers) {
        stopping += has_stop(handler.actions) ? 1 : 0;
    }
    check(row.handlers.size() == 3 && stopping == 2, "two of the three handlers stop propagation");
    const ir::Action& first = row.handlers.front().actions.front();
    check(first.kind == ir::ActionKind::StopPropagation && first.target.empty() && !first.value,
          "the first action is a bare stopPropagation");
    check(row.handlers.front().actions.size() == 2 &&
              row.handlers.front().actions[1].kind == ir::ActionKind::Set,
          "the setter after it is kept, in order");
    const std::string json = ir::write_ir_json(*module);
    check(json.find("\"kind\":\"stopPropagation\"") != std::string::npos ||
              json.find("\"kind\": \"stopPropagation\"") != std::string::npos,
          "the IR JSON names the action kind");
}

void test_codegen() {
    auto module = lower_row(kSource);
    if (!module) {
        return;
    }
    const auto generated = tessera::compiler::codegen::generate(*module, {}, std::nullopt);
    check(generated.has_value(), "the component generates");
    if (!generated) {
        return;
    }
    std::string text;
    for (const auto& file : *generated) {
        text += file.text;
    }
    const auto count = [&](std::string_view needle) {
        int found = 0;
        for (auto at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) {
            ++found;
        }
        return found;
    };
    check(text.find("bool stop_propagation_requested_ = false;") != std::string::npos,
          "the owner declares the request flag");
    check(count("stop_propagation_requested_ = true;") == 2,
          "each stopping handler records the request");
    check(count("event.stop_propagation();") == 2,
          "exactly the two stopping handlers' adapters end the dispatch");
    // Each stopping adapter clears the flag before the call and again in its read-back.
    check(count("component->stop_propagation_requested_ = false;") == 4,
          "an adapter clears a stale request before it calls");
}

void test_plain_handler_emits_nothing() {
    auto module = lower_row("export function P() {\n"
                            "  const [n, setN] = useState<int>(0);\n"
                            "  return <Button onClick={() => setN(1)}><Text>x</Text></Button>;\n"
                            "}\n");
    if (!module) {
        return;
    }
    const auto generated = tessera::compiler::codegen::generate(*module, {}, std::nullopt);
    check(generated.has_value(), "a plain component generates");
    if (generated) {
        std::string text;
        for (const auto& file : *generated) {
            text += file.text;
        }
        check(text.find("stop_propagation") == std::string::npos,
              "a component with no stopPropagation keeps its previous bytes");
    }
}

// The first error code of a handler body that must not lower; empty when accepted.
std::string first_error(const std::string& handler) {
    const std::string text = "export function A() {\n  const [n, setN] = useState<int>(0);\n"
                             "  return <Button onClick={" +
                             handler + "}><Text>x</Text></Button>;\n}\n";
    const auto fixture = parse_file_raw("ui/A.tsx", text);
    if (!fixture->parsed.ok()) {
        return "parse:" + std::string(fixture->parsed.diagnostics.front().code);
    }
    if (fixture->analyzed.has_errors()) {
        return "analysis:" + std::string(fixture->analyzed.diagnostics.front().code);
    }
    const auto source = fixture->module_source();
    auto lowered = lowering::lower_module(source, "m");
    return lowered ? std::string() : std::string(lowered.error().front().code);
}

void test_rejections() {
    check_eq(first_error("(e) => { e.stopPropagation(); }"), "", "the plain form is accepted");
    check(!first_error("(e) => { n.stopPropagation(); }").empty(),
          "a call on a state name is not the event");
    check(!first_error("(e) => { e.stopPropagation(1); }").empty(), "the call takes no arguments");
}

} // namespace

int main() {
    test_lowering_and_validation();
    test_codegen();
    test_plain_handler_emits_nothing();
    test_rejections();
    return finish("lowering stop propagation tests");
}
