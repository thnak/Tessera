// SPDX-License-Identifier: MIT
//
// `packages/tessera-ui/TextField.tsx` (ADR-047, issues #1246 and #1090): the single-line library
// field forwards its payload-free `onSubmit` prop to the `TextInput` intrinsic, which codegen
// turns into the editor's Enter dispatch (`set_submit_on_enter(true)` and a `TextSubmit` binding).
// The field keeps `useState`, so it lowers as a project; the test lowers it, assigns identity,
// validates, generates, and checks that both the `onSubmit` prop and the resulting runtime wiring
// are present. It also checks that the field does not exceed the node's event-binding budget.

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

std::string concatenated(const std::vector<codegen::GeneratedFile>& files) {
    std::string out;
    for (const codegen::GeneratedFile& file : files) {
        out += file.path + "\n" + file.text;
    }
    return out;
}

bool declares_prop(const ir::Component& component, std::string_view name) {
    for (const ir::Prop& prop : component.props) {
        if (prop.name == name) {
            return true;
        }
    }
    return false;
}

// The field lowered with the multi-root FieldLabel and FieldStatus it composes (ADR-133), which are
// its sibling files.
lowering::ModuleLoweringResult lower_field(const std::string& path, const std::string& name,
                                           const std::string& text) {
    const std::string dir = path.substr(0, path.rfind('/') + 1);
    Project project;
    for (const char* part : {"FieldLabel", "FieldStatus"}) {
        project.add(parse_file(std::string("packages/tessera-ui/") + part + ".tsx",
                               read((dir + part + ".tsx").c_str())));
    }
    project.add(parse_file("packages/tessera-ui/" + name + ".tsx", text));
    return project.lower(name);
}

// The TextInput node that receives the forwarded callback (the only node with an `onSubmit`).
const ir::Node* input_node_with_submit(const ir::Node& node) {
    if (node.kind == ir::NodeKind::TextInput && node.events.contains("onSubmit")) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = input_node_with_submit(child)) {
            return found;
        }
    }
    return nullptr;
}

void test_submit_forwarding() {
    const std::string text = read(TESSERA_TEXT_FIELD_TSX);
    check(!text.empty(), "TextField.tsx is readable");
    auto result = lower_field(TESSERA_TEXT_FIELD_TSX, "TextField", text);
    check(result.has_value(), "TextField lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* component = find_component(*result, "TextField");
    check(component != nullptr, "the TextField component exists");
    if (component == nullptr) {
        return;
    }
    check(declares_prop(*component, "onSubmit"), "TextField declares an `onSubmit` prop");
    const ir::Node* input = input_node_with_submit(component->root);
    check(input != nullptr, "the TextInput node carries `onSubmit`");
    if (input == nullptr) {
        return;
    }
    // The editor takes six of the eight slots, `onChange` a seventh; `onSubmit` must fit the last.
    check(input->events.size() == 2, "the input binds exactly `onChange` and `onSubmit`");
    check(input->events.contains("onChange"), "the input keeps its `onChange` handler");
    check(component->state.size() == 1 && component->state.front().type == "string",
          "the value stays in one string state");

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(),
          "TextField identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(),
          "TextField validates: " + (diagnostics.empty() ? std::string() : diagnostics[0].message));

    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "TextField generates C++");
    if (!generated) {
        return;
    }
    const std::string source = concatenated(*generated);
    check(contains(source, "set_submit_on_enter(true)"),
          "the generated editor dispatches Enter as a submit");
    check(contains(source, "EventType::TextSubmit"), "the input binds the TextSubmit scene event");
    check(contains(source, "prop_onSubmit_()"), "the handler calls the forwarded prop");
}

// The TextArea node of a lowered field (the only TextArea in the tree).
const ir::Node* text_area_node(const ir::Node& node) {
    if (node.kind == ir::NodeKind::TextArea) {
        return &node;
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Node* found = text_area_node(child)) {
            return found;
        }
    }
    return nullptr;
}

// Issue #1252: TextAreaField's `rows` prop reaches the TextArea node, and the generated base
// applies it as an inline min-height (the schema accepted the prop for years; codegen dropped it).
void test_text_area_rows() {
    const std::string text = read(TESSERA_TEXT_AREA_FIELD_TSX);
    check(!text.empty(), "TextAreaField.tsx is readable");
    auto result = lower_field(TESSERA_TEXT_AREA_FIELD_TSX, "TextAreaField", text);
    check(result.has_value(), "TextAreaField lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* component = find_component(*result, "TextAreaField");
    check(component != nullptr, "the TextAreaField component exists");
    if (component == nullptr) {
        return;
    }
    check(declares_prop(*component, "rows"), "TextAreaField declares a `rows` prop");
    const ir::Node* area = text_area_node(component->root);
    check(area != nullptr, "TextAreaField renders a TextArea");
    if (area == nullptr) {
        return;
    }
    check(area->props.contains("rows"), "the TextArea node receives `rows`");

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(),
          "TextAreaField identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "TextAreaField validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(),
          "TextAreaField generates C++" +
              (generated ? std::string() : ": " + generated.error().front()));
    if (!generated) {
        return;
    }
    const std::string source = concatenated(*generated);
    check(contains(source, "set_inline_style(tessera::ui::style::PropertyId::MinHeight"),
          "rows reaches the node as an inline min-height (issue #1252)");
}

// The text-area field is multi-line: Enter inserts a line break, so it must not take `onSubmit`.
void test_text_area_does_not_submit() {
    const std::string text = read(TESSERA_TEXT_AREA_FIELD_TSX);
    check(!text.empty(), "TextAreaField.tsx is readable");
    auto result = lower_field(TESSERA_TEXT_AREA_FIELD_TSX, "TextAreaField", text);
    check(result.has_value(), "TextAreaField lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* component = find_component(*result, "TextAreaField");
    check(component != nullptr, "the TextAreaField component exists");
    if (component == nullptr) {
        return;
    }
    check(!declares_prop(*component, "onSubmit"),
          "TextAreaField does not offer `onSubmit` (Enter is a newline)");
    check(input_node_with_submit(component->root) == nullptr,
          "TextAreaField does not bind `onSubmit`");
}

} // namespace

int main() {
    test_submit_forwarding();
    test_text_area_rows();
    test_text_area_does_not_submit();
    return jsx_test::finish("library text field submit");
}
