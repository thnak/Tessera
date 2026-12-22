// SPDX-License-Identifier: MIT

// The layout and utility library components (ADR-064, docs/specs/components/{Center,LineClamp,
// MetadataList,OverflowList,Resizable,MediaTheme,SyntaxTheme,TwoPane}.md) lower, get identity,
// validate and generate C++, and each sheet styles its public parts. The table below is the
// contract: file stem, component name and the classes its sheet must define.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#ifndef TESSERA_UI_PACKAGE_DIR
#error "TESSERA_UI_PACKAGE_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;

struct Case {
    const char* file;  // the TSX stem, also the component name
    const char* sheet; // the CSS file
    std::vector<const char*> classes;
};

std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void check_component(const Case& c) {
    const std::string name = c.file;
    const std::string dir = std::string(TESSERA_UI_PACKAGE_DIR) + "/";
    const std::string text = read(dir + name + ".tsx");
    check(!text.empty(), name + ".tsx is readable");
    auto fixture = parse_file("ui/" + name + ".tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), name);
    check(result.has_value(), name + " lowers: " + first_message(result));
    if (result) {
        check(find_component(*result, name) != nullptr, "the " + name + " component exists");
        ir::IrModule module;
        module.name = result->name;
        module.components = std::move(result->components);
        module.bindings = std::move(result->bindings);
        check(ids::assign_identity(module, "tessera-ui-test").has_value(),
              name + " identity assigns");
        const auto diagnostics = ir::validate(module);
        check(diagnostics.empty(),
              name +
                  " validates: " + (diagnostics.empty() ? std::string() : diagnostics[0].message));
    }
    const std::string css = read(dir + c.sheet);
    check(!css.empty(), std::string(c.sheet) + " is readable");
    for (const char* cls : c.classes) {
        check(css.find(cls) != std::string::npos, std::string(c.sheet) + " styles " + cls);
    }
}

} // namespace

int main() {
    const std::vector<Case> cases = {
        {"Center",
         "center.css",
         {".tctr-both", ".tctr-horizontal", ".tctr-vertical", ".tctr-content"}},
        {"LineClamp", "line-clamp.css", {".tlc-1", ".tlc-3", ".tlc-6"}},
        {"MetadataList", "metadata-list.css", {".tml-title", ".tml-disclosure", ".tml-body"}},
        {"MetadataItem", "metadata-list.css", {".tml-item", ".tml-label", ".tml-value"}},
        {"OverflowList", "overflow-list.css", {".tofl-items", ".tofl-more", ".tofl-more-label"}},
        {"Resizable",
         "resizable.css",
         {".tres-handle", ".tres-grab", ".tres-grip", ".tres-edge-start"}},
        {"MediaTheme", "media-theme.css", {".tmt-auto", ".tmt-dark", "--media-scrim"}},
        {"SyntaxTheme", "syntax-theme.css", {".tsyn-light", ".tsyn-dark", "--syntax-keyword"}},
        {"TwoPane",
         "two-pane.css",
         {".ttwo", ".ttwo-pane", ".ttwo-pane-first", ".ttwo-pane-second",
          "horizontal-viewport-segments: 2", "vertical-viewport-segments: 2"}},
    };
    for (const Case& c : cases) {
        check_component(c);
    }
    return jsx_test::finish("library layout and utility");
}
