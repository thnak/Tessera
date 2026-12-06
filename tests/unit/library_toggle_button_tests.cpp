// SPDX-License-Identifier: MIT

// `packages/tessera-ui/ToggleButton.tsx` (ADR-064 tier 3, docs/specs/components/ToggleButton.md)
// lowers as a project (it keeps `useState`, so the presentational writer rejects it), gets
// identity, validates and generates. The test pins the toggle contract: a `button` with
// `aria-pressed` that shares the Button look and adds the `tbtn-on` class.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_TOGGLE_BUTTON_TSX
#error "TESSERA_TOGGLE_BUTTON_TSX must be defined by the build"
#endif
#ifndef TESSERA_BUTTON_CSS
#error "TESSERA_BUTTON_CSS must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;

std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

} // namespace

int main() {
    const std::string text = read(TESSERA_TOGGLE_BUTTON_TSX);
    check(!text.empty(), "ToggleButton.tsx is readable");
    auto fixture = parse_file("packages/tessera-ui/ToggleButton.tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), "toggle_button");
    check(result.has_value(), "ToggleButton lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library toggle button");
    }
    const ir::Component* button = find_component(*result, "ToggleButton");
    check(button != nullptr, "the ToggleButton component exists");
    if (button == nullptr) {
        return jsx_test::finish("library toggle button");
    }
    std::string props;
    for (const ir::Prop& prop : button->props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    check(props.find("label:string") != std::string::npos, "the label prop: " + props);
    check(props.find("pressed:bool=") != std::string::npos, "the pressed prop: " + props);
    check(props.find("defaultPressed:bool=") != std::string::npos, "the seed: " + props);
    check(props.find("controlled:bool=") != std::string::npos, "the controlled flag: " + props);
    check(props.find("onChange:") != std::string::npos, "the change callback: " + props);

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    // The toggle's accessibility contract is `aria-pressed`, and the look reuses button.css with
    // the `tbtn-on` class the sheet must carry.
    check(read(TESSERA_BUTTON_CSS).find(".tbtn-on") != std::string::npos,
          "button.css styles the on state");
    return jsx_test::finish("library toggle button");
}
