// SPDX-License-Identifier: MIT
//
// `packages/tessera-ui/{TextField,TextAreaField}.tsx` (ADR-047, issue #1083): the library fields
// forward `onFocus` and `onBlur` on their root box instead of the input's event slots. `Focus` and
// `Blur` bindings bubble from a descendant to an ancestor, so the input keeps its slots for the
// editor (`onChange`, plus `onSubmit` on the single-line field). Both fields keep `useState`, so
// they lower as projects; the test lowers each, checks the props and the bindings, validates, and
// checks the generated handlers.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef TESSERA_TEXT_FIELD_TSX
#error "TESSERA_TEXT_FIELD_TSX must be defined by the build"
#endif
#ifndef TESSERA_TEXT_AREA_FIELD_TSX
#error "TESSERA_TEXT_AREA_FIELD_TSX must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

bool declares_prop(const ir::Component& component, std::string_view name) {
    for (const ir::Prop& prop : component.props) {
        if (prop.name == name) {
            return true;
        }
    }
    return false;
}

// The first node of `kind` reachable from `node` (the field's input or area).
const ir::Node* find_kind(const ir::Node& node, ir::NodeKind kind) {
    if (node.kind == kind) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = find_kind(child, kind)) {
            return found;
        }
    }
    return nullptr;
}

void check_field(const char* tsx_path, const char* name, ir::NodeKind input_kind,
                 std::size_t input_event_count) {
    const std::string text = read(tsx_path);
    check(!text.empty(), std::string(name) + ".tsx is readable");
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
    check(declares_prop(*component, "onFocus") && declares_prop(*component, "onBlur"),
          std::string(name) + " declares onFocus and onBlur");
    check(component->root.kind == ir::NodeKind::View,
          std::string(name) + "'s root is the ttf View");
    check(component->root.events.contains("onFocus") && component->root.events.contains("onBlur"),
          std::string(name) + " binds focus/blur on the root box");
    const ir::Node* input = find_kind(component->root, input_kind);
    check(input != nullptr, std::string(name) + " renders its input");
    if (input != nullptr) {
        check(!input->events.contains("onFocus") && !input->events.contains("onBlur"),
              std::string(name) + " does not bind focus/blur on the input");
        check(input->events.size() == input_event_count,
              std::string(name) + " input keeps " + std::to_string(input_event_count) +
                  " event bindings, got " + std::to_string(input->events.size()));
    }

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(),
          std::string(name) + " identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), std::string(name) + " validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(),
          std::string(name) + " generates C++" +
              (generated ? std::string() : ": " + generated.error().front()));
    if (!generated) {
        return;
    }
    std::string source;
    for (const codegen::GeneratedFile& file : *generated) {
        source += file.text;
    }
    check(contains(source, "prop_onFocus_()"), std::string(name) + " calls the onFocus prop");
    check(contains(source, "prop_onBlur_()"), std::string(name) + " calls the onBlur prop");
}

} // namespace

int main() {
    // TextInput binds `onChange` and `onSubmit`; TextArea only `onChange`.
    check_field(TESSERA_TEXT_FIELD_TSX, "TextField", ir::NodeKind::TextInput, 2);
    check_field(TESSERA_TEXT_AREA_FIELD_TSX, "TextAreaField", ir::NodeKind::TextArea, 1);
    return jsx_test::finish("library field focus");
}
