// SPDX-License-Identifier: MIT

// `packages/tessera-ui/Kbd.tsx` and `Code.tsx` (ADR-064 tier 1,
// docs/specs/components/{Kbd,Code}.md) lower, get identity, validate and generate C++. Both are
// presentational label-in-a-box primitives, so the test pins the prop record, the decorative
// contract and the sheet rules that draw the cap and the inline span.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_KBD_TSX
#error "TESSERA_KBD_TSX must be defined by the build"
#endif
#ifndef TESSERA_CODE_TSX
#error "TESSERA_CODE_TSX must be defined by the build"
#endif
#ifndef TESSERA_KBD_CSS
#error "TESSERA_KBD_CSS must be defined by the build"
#endif
#ifndef TESSERA_CODE_CSS
#error "TESSERA_CODE_CSS must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;

std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// One component: its only prop is the label string, its root is a View, and the sheet styles it.
void check_label_component(const char* tsx_path, const char* css_path, const char* name,
                           const char* root_class) {
    const std::string text = read(tsx_path);
    check(!text.empty(), std::string(name) + ".tsx is readable");
    auto fixture = parse_file(std::string("ui/") + name + ".tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), name);
    check(result.has_value(), std::string(name) + " lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* component = find_component(*result, name);
    check(component != nullptr, std::string("the ") + name + " component exists");
    if (component == nullptr) {
        return;
    }
    std::string props;
    for (const ir::Prop& prop : component->props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    check(props == "label:string ", std::string(name) + " props: " + props);
    check(component->root.kind == ir::NodeKind::View, std::string(name) + " root is a View");

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(),
          std::string(name) + " identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), std::string(name) + " validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));

    const std::string css = read(css_path);
    check(css.find(root_class) != std::string::npos,
          std::string(name) + "'s sheet styles " + root_class);
}

} // namespace

int main() {
    check_label_component(TESSERA_KBD_TSX, TESSERA_KBD_CSS, "Kbd", ".tkbd");
    check_label_component(TESSERA_CODE_TSX, TESSERA_CODE_CSS, "Code", ".tcode");
    // The mono face is what makes both read as code: a sheet that dropped it would silently lose
    // the distinction, so pin it.
    check(read(TESSERA_KBD_CSS).find("var(--font-mono)") != std::string::npos,
          "the key cap uses the mono face");
    check(read(TESSERA_CODE_CSS).find("var(--font-mono)") != std::string::npos,
          "the inline code uses the mono face");
    return jsx_test::finish("library kbd and code");
}
