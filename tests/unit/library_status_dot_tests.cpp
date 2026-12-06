// SPDX-License-Identifier: MIT

// `packages/tessera-ui/StatusDot.tsx` (ADR-064 tier 1, docs/specs/components/StatusDot.md) lowers,
// gets identity, validates and generates C++. Its accessibility contract is the branching one: a
// labelled dot is a named `status` region, an unlabelled one is decorative, and status-dot.css
// styles every class the component can set.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_STATUS_DOT_TSX
#error "TESSERA_STATUS_DOT_TSX must be defined by the build"
#endif
#ifndef TESSERA_STATUS_DOT_CSS
#error "TESSERA_STATUS_DOT_CSS must be defined by the build"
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
    const std::string text = read(TESSERA_STATUS_DOT_TSX);
    check(!text.empty(), "StatusDot.tsx is readable");
    auto fixture = parse_file("ui/StatusDot.tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), "status_dot");
    check(result.has_value(), "StatusDot lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library status dot");
    }
    const ir::Component* dot = find_component(*result, "StatusDot");
    check(dot != nullptr, "the StatusDot component exists");
    if (dot == nullptr) {
        return jsx_test::finish("library status dot");
    }
    std::string props;
    for (const ir::Prop& prop : dot->props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    check(props == "tone:string= pulse:bool= ", "the declared props: " + props);

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    check(codegen::generate(module, {}, std::nullopt).has_value(), "it generates C++");

    const std::string css = read(TESSERA_STATUS_DOT_CSS);
    for (const char* rule : {".stdot", ".stdot-accent", ".stdot-success", ".stdot-warning",
                             ".stdot-danger", ".stdot-pulse"}) {
        check(css.find(rule) != std::string::npos, std::string("status-dot.css styles ") + rule);
    }
    check(css.find("prefers-reduced-motion") != std::string::npos,
          "the pulse is turned off under reduced motion");
    return jsx_test::finish("library status dot");
}
