// SPDX-License-Identifier: MIT

// Custom-element TSX lowering (issue #1432 slice 6, docs/specs/custom-elements-v1.md section 4):
// the literal `element` id resolves against the project manifest, the `props` object literal locks
// to the manifest prop schema (unknown, duplicate, missing required), manifest events lower with
// their generated payload record and input events gate on the manifest `input` list, common
// attributes still apply, and the leaf children rule holds.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace {

using namespace lowering_module_test;

lowering::CustomElementSpec gauge_spec() {
    lowering::CustomElementSpec spec;
    spec.id = "Gauge";
    spec.props = {
        {"value", "float", true},
        {"tint", "color", false},
        {"label", "string", false},
    };
    lowering::CustomElementEventSpec select;
    select.name = "select";
    select.payload = {{"id", "int"}, {"position", "vec3"}, {"tags", "string[]"}};
    lowering::CustomElementEventSpec hovered;
    hovered.name = "hovered";
    hovered.payload = {{"id", "int"}};
    spec.events = {select, hovered};
    spec.input = {"pointer", "wheel"};
    return spec;
}

std::vector<ir::IrDiagnostic> validate_module(lowering::LoweredModule& lowered) {
    ir::IrModule module;
    module.name = std::move(lowered.name);
    module.components = std::move(lowered.components);
    module.bindings = std::move(lowered.bindings);
    module.stylesheets = std::move(lowered.stylesheets);
    module.types = std::move(lowered.types);
    module.stores = std::move(lowered.stores);
    if (!tessera::compiler::ids::assign_identity(module, "custom-element").has_value()) {
        return {ir::IrDiagnostic{"TESSERA_IR_IDENTITY", "identity fails", {}}};
    }
    return ir::validate(module);
}

void test_valid_props_events_and_common_attributes() {
    const auto fixture = parse_file(
        "ui/App.tsx",
        "import { CustomElement } from \"tessera\";\n"
        "function App() {\n"
        "  const [n, setN] = useState<int>(0);\n"
        "  return <CustomElement element=\"Gauge\" className=\"box\" automationId=\"7\"\n"
        "      props={{ value: 0.5, tint: \"#fff\", label: \"L\" }}\n"
        "      onSelect={(e) => setN(e.id)} onPointer={(e) => setN(e.partId)} />;\n"
        "}\n");
    const std::vector<lowering::CustomElementSpec> specs{gauge_spec()};
    const std::vector<lowering::ModuleSource> sources{fixture->module_source()};
    auto result = lowering::lower_project(sources, "app", {}, {}, specs);
    check(result.has_value(), "a valid CustomElement lowers");
    if (!result) {
        return;
    }
    const ir::Component* app = find_component(*result, "App");
    check(app != nullptr, "App is present");
    if (app == nullptr) {
        return;
    }
    const ir::Node& root = app->root;
    check_eq(std::string(ir::node_kind_name(root.kind)), "CustomElement", "the IR node kind");
    check_eq(root.element, "Gauge", "the manifest id is the node element");
    check(root.props.contains("value") && root.props.contains("tint") &&
              root.props.contains("label"),
          "manifest props are flattened into node props");
    check(root.props.contains("className"), "className stays a common prop");
    check_eq(root.automation_id, "7", "automationId applies");
    check(root.events.contains("onSelect"), "a manifest event lowers");
    check(root.events.contains("onPointer"), "a declared input event lowers");
    check(root.events.contains("onSelect") && root.events.at("onSelect").starts_with("handler::"),
          "the inline arrow becomes a handler");
    const ir::Handler* select_handler = nullptr;
    for (const ir::Handler& handler : app->handlers) {
        if (root.events.contains("onSelect") && handler.id == root.events.at("onSelect")) {
            select_handler = &handler;
        }
    }
    check(select_handler != nullptr && select_handler->params.size() == 1 &&
              select_handler->params[0].name == "e" &&
              select_handler->params[0].type == "CustomElement_Gauge_select",
          "the manifest event parameter names the generated payload record");
    bool select_record = false;
    for (const ir::RecordType& record : result->types) {
        if (record.name != "CustomElement_Gauge_select") {
            continue;
        }
        select_record = true;
        check(record.id == "type::CustomElement_Gauge_select", "the record id");
        check(record.members.size() == 3 && record.members[0].name == "id" &&
                  record.members[0].type == "int" && record.members[1].name == "position" &&
                  record.members[1].type == "vec3" && record.members[2].name == "tags" &&
                  record.members[2].type == "list<string>",
              "the payload fields become record members in manifest order");
    }
    check(select_record, "the bound event payload record is synthesized");
    check(std::ranges::none_of(result->types,
                               [](const ir::RecordType& record) {
                                   return record.name == "CustomElement_Gauge_hovered";
                               }),
          "an unbound manifest event gets no dead record");
    const ir::Handler* pointer_handler = nullptr;
    for (const ir::Handler& handler : app->handlers) {
        if (root.events.contains("onPointer") && handler.id == root.events.at("onPointer")) {
            pointer_handler = &handler;
        }
    }
    check(pointer_handler != nullptr && pointer_handler->params.size() == 1 &&
              pointer_handler->params[0].type == "ElementEvent",
          "the generic input handler takes the generated ElementEvent record");
    bool element_event_record = false;
    for (const ir::RecordType& record : result->types) {
        if (record.name != "ElementEvent") {
            continue;
        }
        element_event_record = true;
        check(record.members.size() >= 8 && record.members.front().name == "kind" &&
                  record.members.front().type == "string",
              "ElementEvent exposes the normalized input fields");
    }
    check(element_event_record, "the generic input payload record is synthesized");
    const std::vector<ir::IrDiagnostic> diagnostics = validate_module(*result);
    check(diagnostics.empty(), "the lowered module validates" +
                                   (diagnostics.empty() ? std::string()
                                                        : ": " + diagnostics.front().code + " " +
                                                              diagnostics.front().message));
}

void test_event_setter_and_common_size_change() {
    const auto fixture = parse_file(
        "ui/App.tsx",
        "import { CustomElement } from \"tessera\";\n"
        "function App() {\n"
        "  const [n, setN] = useState<int>(0);\n"
        "  return <CustomElement element=\"Gauge\" props={{ value: 1 }} onSelect={setN}\n"
        "      onSizeChange={() => setN(2)} />;\n"
        "}\n");
    const std::vector<lowering::CustomElementSpec> specs{gauge_spec()};
    const std::vector<lowering::ModuleSource> sources{fixture->module_source()};
    const auto result = lowering::lower_project(sources, "app", {}, {}, specs);
    check(result.has_value(), "a setter reference and onSizeChange lower");
    if (!result) {
        return;
    }
    const ir::Component* app = find_component(*result, "App");
    check(app != nullptr, "App is present");
    if (app == nullptr) {
        return;
    }
    check(app->root.events.contains("onSelect"), "the setter reference lowers as an event binding");
    check(app->root.events.contains("onSizeChange"), "onSizeChange is still a common event");
}

void test_errors() {
    const std::vector<lowering::CustomElementSpec> specs{gauge_spec()};
    const auto lower_source = [&](std::string body) {
        const auto fixture = parse_file(
            "ui/App.tsx", "import { CustomElement } from \"tessera\";\nfunction App() {\n" +
                              std::string(body) + "}\n");
        const std::vector<lowering::ModuleSource> sources{fixture->module_source()};
        return lowering::lower_project(sources, "app", {}, {}, specs);
    };
    check_eq(first_code(lower_source("return <CustomElement element=\"Nope\" />;\n")),
             "TESSERA_JSX_CUSTOM_ELEMENT_UNKNOWN", "an unknown element id");
    check_eq(first_code(lower_source("return <CustomElement props={{ value: 1 }} />;\n")),
             "TESSERA_JSX_PROP_REQUIRED", "a missing element attribute");
    check_eq(first_code(lower_source("const [id, setId] = useState<string>(\"Gauge\");\n"
                                     "return <CustomElement element={id} />;\n")),
             "TESSERA_IR_UNSUPPORTED", "a dynamic element id");
    check_eq(first_code(lower_source(
                 "return <CustomElement element=\"Gauge\" props={{ value: 1, nope: 2 }} />;\n")),
             "TESSERA_IR_UNKNOWN_PROP", "an unknown manifest prop");
    check_eq(first_code(lower_source("return <CustomElement element=\"Gauge\" />;\n")),
             "TESSERA_JSX_PROP_REQUIRED", "a missing required manifest prop");
    check_eq(first_code(lower_source(
                 "return <CustomElement element=\"Gauge\" props={{ value: 1, value: 2 }} />;\n")),
             "TESSERA_IR_MALFORMED", "a duplicate manifest prop");
    check_eq(first_code(lower_source("return <CustomElement element=\"Gauge\" props={1} />;\n")),
             "TESSERA_IR_UNSUPPORTED", "a non-literal props argument");
    check_eq(first_code(lower_source("return <CustomElement element=\"Gauge\" props={{ value: 1 "
                                     "}}><View /></CustomElement>;\n")),
             "TESSERA_IR_UNSUPPORTED", "children are rejected (leaf)");
    check_eq(first_code(lower_source("return <CustomElement element=\"Gauge\" props={{ value: 1 }} "
                                     "onHover={() => {}} />;\n")),
             "TESSERA_IR_UNKNOWN_PROP", "an undeclared manifest event");
    check_eq(
        first_code(lower_source(
            "return <CustomElement element=\"Gauge\" props={{ value: 1 }} onKey={() => {}} />;\n")),
        "TESSERA_IR_UNKNOWN_PROP", "an input event the manifest does not declare");
    check_eq(first_code(lower_source("return <CustomElement element=\"Gauge\" props={{ value: 1 }} "
                                     "{...{ value: 1 }} />;\n")),
             "TESSERA_IR_UNSUPPORTED", "a spread on CustomElement");
}

void test_unknown_when_no_manifest() {
    const auto fixture = parse_file(
        "ui/App.tsx", "import { CustomElement } from \"tessera\";\n"
                      "function App() { return <CustomElement element=\"Gauge\" />; }\n");
    const std::vector<lowering::ModuleSource> sources{fixture->module_source()};
    const auto result = lowering::lower_project(sources, "app");
    check(!result.has_value() && first_code(result) == "TESSERA_JSX_CUSTOM_ELEMENT_UNKNOWN",
          "without a manifest every element id is unknown");
}

} // namespace

int main() {
    test_valid_props_events_and_common_attributes();
    test_event_setter_and_common_size_change();
    test_errors();
    test_unknown_when_no_manifest();
    return finish("lowering_custom_element tests");
}
