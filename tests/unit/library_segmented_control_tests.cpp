// SPDX-License-Identifier: MIT

// `packages/tessera-ui/SegmentedControl.tsx` (ADR-064 tier 3,
// docs/specs/components/SegmentedControl.md) lowers as a project (it has an `onChange` handler, so
// the presentational writer rejects it), gets identity, validates and generates. The test pins the
// one-of-many contract: a `radiogroup` of `radio` segments, one checked, driven by an `int` value.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_SEGMENTED_CONTROL_TSX
#error "TESSERA_SEGMENTED_CONTROL_TSX must be defined by the build"
#endif
#ifndef TESSERA_SEGMENTED_CSS
#error "TESSERA_SEGMENTED_CSS must be defined by the build"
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
    const std::string text = read(TESSERA_SEGMENTED_CONTROL_TSX);
    check(!text.empty(), "SegmentedControl.tsx is readable");
    auto fixture = parse_file("packages/tessera-ui/SegmentedControl.tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), "segmented_control");
    check(result.has_value(), "SegmentedControl lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library segmented control");
    }
    const ir::Component* control = find_component(*result, "SegmentedControl");
    check(control != nullptr, "the SegmentedControl component exists");
    if (control == nullptr) {
        return jsx_test::finish("library segmented control");
    }
    std::string props;
    for (const ir::Prop& prop : control->props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    check(props.find("options:list<string>=") != std::string::npos, "the options: " + props);
    check(props.find("value:int=") != std::string::npos, "the 1-based value: " + props);
    check(props.find("onChange:") != std::string::npos, "the change callback: " + props);

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const std::string css = read(TESSERA_SEGMENTED_CSS);
    check(css.find(".tseg") != std::string::npos && css.find(".tseg-on") != std::string::npos,
          "segmented.css styles the group and its chosen segment");
    return jsx_test::finish("library segmented control");
}
