// SPDX-License-Identifier: MIT

// `Map` (packages/tessera-ui, docs/specs/components/Map.md) lowers, gets identity, validates and
// generates C++, and its sheet styles every class the component uses with theme tokens only. The
// engine behind the surface box is covered by the map_* tests. This is the compile-time half of the
// verification; the gallery behavior half is listed in _registration/Map.txt.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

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

bool has_prop(const ir::Component& component, const std::string& name, const std::string& type) {
    for (const ir::Prop& prop : component.props) {
        if (prop.name == name && prop.type == type) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    const std::string dir = std::string(TESSERA_LIBRARY_DIR) + "/";
    std::string tsx = read(dir + "Map.tsx");
    check(!tsx.empty(), "Map.tsx is readable");
    Project project;
    project.add(parse_file("packages/tessera-ui/Map.tsx", std::move(tsx)));
    auto result = project.lower("map");
    check(result.has_value(), "Map lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library map");
    }
    if (const ir::Component* map = find_component(*result, "Map")) {
        check(has_prop(*map, "label", "string") && has_prop(*map, "id", "string"),
              "label and id are strings");
        check(has_prop(*map, "attribution", "string"), "attribution is a required string prop");
    } else {
        check(false, "component Map exists");
    }

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    module.stylesheets = std::move(result->stylesheets);
    module.types = std::move(result->types);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(),
          "the module generates C++: " + (generated ? std::string() : generated.error().front()));

    const std::string css = read(dir + "map.css");
    for (const char* part : {".tmap {", ".tmap-surface {", ".tmap-controls {", ".tmap-zoom {",
                             ".tmap-attribution {"}) {
        check(css.find(part) != std::string::npos, std::string("map.css styles ") + part);
    }
    check(css.find('#') == std::string::npos && css.find("rgb") == std::string::npos,
          "map.css has no colour literals");
    return jsx_test::finish("library map");
}
