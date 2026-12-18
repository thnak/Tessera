// SPDX-License-Identifier: MIT
//
// The `part` attribute (issue #235, docs/specs/stylesheet-v1.md section 6.3, ADR-047 item 3): JSX
// -> IR prop -> generated `set_part`, the static-only rule, and the component name a component
// instance host carries so the host side of `::part()` can name it.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;

// The IR module the codegen library consumes. Assignment (not construction) moves the
// module-level vectors because `ir::Binding` is move-only (it owns `std::optional<Preview>`).
ir::IrModule to_module(lowering::LoweredModule& lowered) {
    ir::IrModule module;
    module.name = std::move(lowered.name);
    module.components = std::move(lowered.components);
    module.bindings = std::move(lowered.bindings);
    module.stylesheets = std::move(lowered.stylesheets);
    return module;
}

std::string generated(std::string_view path, const ir::IrModule& module) {
    const auto files = codegen::generate(module, {}, std::nullopt);
    check(files.has_value(), "codegen succeeds");
    if (!files) {
        return {};
    }
    for (const codegen::GeneratedFile& file : *files) {
        if (file.path == path) {
            return file.text;
        }
    }
    return {};
}

void test_attribute_lowers_to_a_literal_prop() {
    const auto fixture =
        parse_file("ui/App.tsx",
                   "function App() { return <View part=\"label track\"><Text>hi</Text></View>; }");
    auto lowered = lowering::lower_module(fixture->module_source(), "m");
    check(lowered.has_value(), "a module with a `part` attribute lowers");
    if (!lowered) {
        check_eq(first_code(lowered), "", "no error code");
        return;
    }
    const ir::Component* app = find_component(*lowered, "App");
    check(app != nullptr, "App is present");
    if (app == nullptr) {
        return;
    }
    const auto found = app->root.props.find("part");
    check(found != app->root.props.end(), "`part` is an IR prop of the node");
    if (found == app->root.props.end()) {
        return;
    }
    check_eq(expr_text(found->second.get()), "{\"kind\":\"literal\",\"value\":\"label track\"}",
             "the attribute lowers to a literal prop");
}

void test_dynamic_part_is_rejected() {
    // `part` is static metadata of the component source, like `id`: a computed value has no
    // meaning for a selector the engine resolves at run time.
    const auto fixture =
        parse_file("ui/App.tsx", "function App(props: P) { return <View part={props.label} />; }");
    auto lowered = lowering::lower_module(fixture->module_source(), "m");
    check(!lowered.has_value(), "a dynamic `part` is rejected");
    check_eq(first_code(lowered), "TESSERA_IR_UNSUPPORTED",
             "the rejection names the unsupported form");
    check(first_message(lowered).find("part") != std::string::npos,
          "the message names the attribute: " + first_message(lowered));
}

void test_codegen_emits_set_part() {
    const auto fixture =
        parse_file("ui/App.tsx", "function App() { return <View part=\"label\" />; }");
    auto lowered = lowering::lower_module(fixture->module_source(), "m");
    check(lowered.has_value(), "the module lowers");
    if (!lowered) {
        return;
    }
    const std::string source = generated("App.g.hpp", to_module(*lowered));
    check(source.find("->set_part(tessera::ui::style::kClassList<\"label\">);") !=
              std::string::npos,
          "codegen emits set_part with a build-time handle for the part attribute");
    check(source.find("static_names_App") != std::string::npos &&
              source.find("{\"label\", tessera::ui::style::kSymbol<\"label\">}") !=
                  std::string::npos,
          "the part list and its tokens are installed with the component's names");
}

void test_codegen_emits_static_tag() {
    const auto fixture =
        parse_file("ui/App.tsx", "function App() { return <View><h1>x</h1></View>; }");
    auto lowered = lowering::lower_module(fixture->module_source(), "m");
    check(lowered.has_value(), "the heading module lowers");
    if (!lowered) {
        return;
    }
    const std::string source = generated("App.g.hpp", to_module(*lowered));
    check(source.find("->set_element_tag(tessera::ui::style::kSymbol<\"h1\">);") !=
              std::string::npos,
          "codegen emits set_element_tag with a build-time symbol: " + source);
}

void test_component_host_carries_its_name() {
    const auto fixture =
        parse_file("ui/App.tsx", "function Card(props: P) { return <View><Text part=\"label\">x"
                                 "</Text></View>; }\n"
                                 "function App() { return <Card />; }\n");
    auto lowered = lowering::lower_module(fixture->module_source(), "m");
    check(lowered.has_value(), "the composition module lowers");
    if (!lowered) {
        return;
    }
    ir::IrModule module = to_module(*lowered);
    const std::string page = generated("App.g.hpp", module);
    check(page.find("->set_component_name(tessera::ui::style::kSymbol<\"Card\">);") !=
              std::string::npos,
          "the instance host is typed with its component-name symbol");
    check(page.find("{\"Card\", tessera::ui::style::kSymbol<\"Card\">}") != std::string::npos,
          "the callee's component name is installed with the caller's static names");
    const std::string card = generated("Card.g.hpp", module);
    check(card.find("->set_part(tessera::ui::style::kClassList<\"label\">);") != std::string::npos,
          "the component's inner element declares its part");
}

} // namespace

int main() {
    test_attribute_lowers_to_a_literal_prop();
    test_dynamic_part_is_rejected();
    test_codegen_emits_set_part();
    test_codegen_emits_static_tag();
    test_component_host_carries_its_name();
    return finish("part_attribute");
}
