// SPDX-License-Identifier: MIT

// `packages/tessera-ui/CheckboxList.tsx` (ADR-064 tier 3, docs/specs/components/CheckboxList.md)
// lowers as part of a project, gets identity, validates and generates C++. It composes `Checkbox`,
// which keeps state, so it cannot go through the presentational `--emit-library-cpp` writer — this
// is the ordinary codegen path `CapsuleStatus` and `Tabs` take.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_CHECKBOX_LIST_TSX
#error "TESSERA_CHECKBOX_LIST_TSX must be defined by the build"
#endif
#ifndef TESSERA_CHECKBOX_LIST_CSS
#error "TESSERA_CHECKBOX_LIST_CSS must be defined by the build"
#endif
#ifndef TESSERA_LIBRARY_DIR
#error "TESSERA_LIBRARY_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// The library files CheckboxList pulls in. A sibling import resolves to a project file of the same
// name, so the whole dependency chain is parsed as one project (it is what the gallery build does).
void add_library(Project& project, const std::string& relative, const std::string& path) {
    std::string text = read(path);
    check(!text.empty(), relative + " is readable");
    project.add(parse_file("packages/tessera-ui/" + relative, std::move(text)));
}

} // namespace

int main() {
    std::string list_text = read(TESSERA_CHECKBOX_LIST_TSX);
    check(!list_text.empty(), "CheckboxList.tsx is readable");
    Project project;
    project.add(parse_file("packages/tessera-ui/CheckboxList.tsx", std::move(list_text)));
    const std::string dir = TESSERA_LIBRARY_DIR;
    add_library(project, "Checkbox.tsx", dir + "/Checkbox.tsx");
    add_library(project, "Icon.tsx", dir + "/Icon.tsx");
    // Icon imports the generated glyph table, which lives one directory down.
    add_library(project, "icons/IconGlyph.tsx", dir + "/icons/IconGlyph.tsx");

    auto result = project.lower("checkbox_list");
    check(result.has_value(), "CheckboxList lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library checkbox list");
    }
    const ir::Component* list = find_component(*result, "CheckboxList");
    check(list != nullptr, "the CheckboxList component exists");
    if (list == nullptr) {
        return jsx_test::finish("library checkbox list");
    }
    std::string props;
    for (const ir::Prop& prop : list->props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    check(props.find("label:string") != std::string::npos, "the label prop: " + props);
    check(props.find("options:list<string>=") != std::string::npos, "the options list: " + props);
    check(props.find("checkedIndex:int=") != std::string::npos, "the checked-index seed: " + props);
    check(props.find("onToggle:") != std::string::npos, "the toggle callback: " + props);

    check(result->components.size() >= 3, "the project lowers CheckboxList, Checkbox and Icon");
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const std::string css = read(TESSERA_CHECKBOX_LIST_CSS);
    check(css.find(".tcl") != std::string::npos, "the sheet styles the group");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    return jsx_test::finish("library checkbox list");
}
