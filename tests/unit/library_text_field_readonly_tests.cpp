// SPDX-License-Identifier: MIT
//
// `packages/tessera-ui/{TextField,TextAreaField}.tsx` (ADR-047, issue #1090): the library fields
// forward `readOnly` to the intrinsic, which the generated editor wires (`set_read_only`). The
// props are stateful, so both lower as projects; the test lowers each, assigns identity, validates,
// generates, and checks that `readOnly` reaches the `TextInput`/`TextArea` node.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_TEXT_FIELD_TSX
#error "TESSERA_TEXT_FIELD_TSX must be defined by the build"
#endif
#ifndef TESSERA_TEXT_AREA_FIELD_TSX
#error "TESSERA_TEXT_AREA_FIELD_TSX must be defined by the build"
#endif
#ifndef TESSERA_TEXTFIELD_CSS
#error "TESSERA_TEXTFIELD_CSS must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// True when the component declares a `readOnly` prop and some node passes it on.
bool passes_read_only(const ir::Component& component) {
    bool declared = false;
    for (const ir::Prop& prop : component.props) {
        declared = declared || prop.name == "readOnly";
    }
    if (!declared) {
        return false;
    }
    struct Walk {
        static bool forwards(const ir::Node& node) {
            for (const auto& [name, value] : node.props) {
                if (name == "readOnly" && value) {
                    return true;
                }
            }
            for (const ir::Node& child : node.children) {
                if (forwards(child)) {
                    return true;
                }
            }
            return false;
        }
    };
    return Walk::forwards(component.root);
}

void check_field(const char* tsx_path, const char* name) {
    const std::string text = read(tsx_path);
    check(!text.empty(), std::string(name) + ".tsx is readable");
    // The field composes the multi-root FieldLabel and FieldStatus (ADR-133), its sibling files.
    const std::string dir = std::string(tsx_path).substr(0, std::string(tsx_path).rfind('/') + 1);
    Project project;
    for (const char* part : {"FieldLabel", "FieldStatus"}) {
        project.add(parse_file(std::string("packages/tessera-ui/") + part + ".tsx",
                               read((dir + part + ".tsx").c_str())));
    }
    project.add(parse_file(std::string("packages/tessera-ui/") + name + ".tsx", text));
    auto result = project.lower(name);
    check(result.has_value(), std::string(name) + " lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* component = find_component(*result, name);
    check(component != nullptr, std::string("the ") + name + " component exists");
    if (component == nullptr) {
        return;
    }
    check(passes_read_only(*component), std::string(name) + " forwards `readOnly` to its input");
    check(component->state.size() == 1 && component->state.front().type == "string",
          std::string(name) + " keeps its value in one string state");
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(),
          std::string(name) + " identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), std::string(name) + " validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    check(codegen::generate(module, {}, std::nullopt).has_value(),
          std::string(name) + " generates C++");
}

} // namespace

int main() {
    check_field(TESSERA_TEXT_FIELD_TSX, "TextField");
    check_field(TESSERA_TEXT_AREA_FIELD_TSX, "TextAreaField");
    const std::string css = read(TESSERA_TEXTFIELD_CSS);
    check(css.find(".ttf-readonly") != std::string::npos,
          "textfield.css styles the read-only state");
    return jsx_test::finish("library text field readonly");
}
