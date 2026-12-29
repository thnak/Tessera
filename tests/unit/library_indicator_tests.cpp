// SPDX-License-Identifier: MIT

// `packages/tessera-ui/Indicator.tsx` (ADR-064 tier 3, docs/specs/components/Indicator.md) lowers,
// gets identity, validates and generates C++. It is decorative by contract (the control around it
// owns role, name and state), and indicator.css styles every class the component can set.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_INDICATOR_TSX
#error "TESSERA_INDICATOR_TSX must be defined by the build"
#endif
#ifndef TESSERA_INDICATOR_CSS
#error "TESSERA_INDICATOR_CSS must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

} // namespace

int main() {
    const std::string text = read(TESSERA_INDICATOR_TSX);
    check(!text.empty(), "Indicator.tsx is readable");
    auto fixture = parse_file("ui/Indicator.tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), "indicator");
    check(result.has_value(), "Indicator lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library indicator");
    }
    const ir::Component* dot = find_component(*result, "Indicator");
    check(dot != nullptr, "the Indicator component exists");
    if (dot == nullptr) {
        return jsx_test::finish("library indicator");
    }
    std::string props;
    for (const ir::Prop& prop : dot->props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    check(props == "shape:string= on:bool= ", "the declared props: " + props);

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    check(codegen::generate(module, {}, std::nullopt).has_value(), "it generates C++");

    const std::string css = read(TESSERA_INDICATOR_CSS);
    for (const char* rule :
         {".tind", ".tind-mark-check", ".tind-mark-dot", ".tind-mark-dash", ".tind-off"}) {
        check(css.find(rule) != std::string::npos, std::string("indicator.css styles ") + rule);
    }
    // The box carries `tind-<shape>`; a mark rule under the same name would also style the box.
    for (const char* rule : {".tind-check", ".tind-dot", ".tind-dash"}) {
        check(css.find(rule) == std::string::npos,
              std::string("indicator.css does not style the box's shape class ") + rule);
    }
    return jsx_test::finish("library indicator");
}
