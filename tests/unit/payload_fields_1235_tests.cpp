// SPDX-License-Identifier: MIT
//
// Issue #1235, event payload exposure beyond `TextChangeEvent.value`: every readable field of the
// schema's payload records reaches an inline handler expression (TextSelection, CompositionEvent,
// PointerEvent/ClickEvent, WheelEvent, LongPressEvent), a scalar callback payload reaches a
// service call and a condition as well as a setter, and a field with no expression form (or an
// unknown one) is refused by a diagnostic naming the record and field instead of a generic
// unresolved-reference error.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/services/manifest_types.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;
namespace services = tessera::compiler::services;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++jsx_test::failures;
    }
}

bool contains(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

services::ServicesManifest make_manifest() {
    services::ManifestService nav;
    nav.id = "demo.nav";
    nav.name = "Navigator";
    nav.cpp_type = "demo::Navigator";
    nav.header = "demo/navigator.hpp";
    nav.methods.push_back({"open", {{"id", "int"}}, "void"});
    services::ServicesManifest manifest;
    manifest.services.push_back(std::move(nav));
    return manifest;
}

struct Fixture {
    Fixture(std::string text, const services::ServicesManifest* manifest)
        : source(std::move(text)),
          parsed(jsx::parse_module(source)),
          map(source),
          analyzed(rules::analyze_module(*parsed.root, map, {}, nullptr, nullptr, manifest)) {}
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    [[nodiscard]] lowering::ModuleSource module_source() const {
        return lowering::ModuleSource{"ui/Fields.tsx", parsed.root.get(), &analyzed, &map};
    }
    [[nodiscard]] std::string first_code() const {
        return analyzed.diagnostics.empty() ? std::string()
                                            : std::string(analyzed.diagnostics.front().code);
    }

    std::string source;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    rules::AnalyzedModule analyzed;
};

lowering::ModuleLoweringResult lower(const Fixture& file) {
    const std::vector<lowering::ModuleSource> sources{file.module_source()};
    return lowering::lower_project(sources, "demo");
}

ir::IrModule to_module(lowering::ModuleLoweringResult& lowered) {
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    check(ids::assign_identity(module, "demo").has_value(), "identity is assigned");
    return module;
}

std::string component(std::string_view body, std::string_view root) {
    return "import { useState } from \"tessera\";\n"
           "type PickerProps = { onSel?: (e: TextSelection) => void;\n"
           "                     onComp?: (e: CompositionEvent) => void };\n"
           "export function Picker({ onSel, onComp }: PickerProps) {\n"
           "  return <View />;\n"
           "}\n"
           "export function Fields() {\n" +
           std::string(body) + "  return " + std::string(root) + ";\n}\n";
}

// A payload record's readable fields are exposed to setter expressions: the two selection offsets,
// the composition text, the wheel modifiers, the click pointer type and the long-press flag.
void test_payload_record_fields_reach_expressions() {
    const std::string body = "  const [anchor, setAnchor] = useState<int>(0);\n"
                             "  const [text, setText] = useState<string>(\"\");\n"
                             "  const [shifted, setShifted] = useState<bool>(false);\n"
                             "  const [touch, setTouch] = useState<bool>(false);\n"
                             "  const [primary, setPrimary] = useState<bool>(false);\n";
    const std::string root =
        "(\n"
        "    <View onWheel={(e) => setShifted(e.shift || e.ctrl)}\n"
        "          onClick={(e) => setTouch(e.pointerType === \"touch\")}\n"
        "          onLongPress={(e) => setPrimary(e.isPrimary)}>\n"
        "      <Picker onSel={(e: TextSelection) => setAnchor(e.anchor + e.focus)}\n"
        "              onComp={(e: CompositionEvent) => setText(e.text)} />\n"
        "      <Text>{anchor}{text}{shifted}{touch}{primary}</Text>\n"
        "    </View>\n"
        "  )";
    const Fixture file(component(body, root), nullptr);
    check(!file.analyzed.has_errors(), "the payload-field handlers analyse: " + file.first_code());
    lowering::ModuleLoweringResult lowered = lower(file);
    check(lowered.has_value(), "the payload-field handlers lower");
    if (!lowered) {
        return;
    }
    check(lowered->bindings.empty(), "no native binding is needed for the payload fields");
    const ir::IrModule module = to_module(lowered);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value() && !generated->empty(), "the payload-field handlers generate");
    if (!generated || generated->empty()) {
        return;
    }
    const std::string& text = generated->front().text;
    check(contains(text, ".anchor") && contains(text, ".focus"),
          "the TextSelection fields are read as C++");
    check(contains(text, "std::string(e.text)"), "the CompositionEvent text is copied");
    check(contains(text, "e.shift") && contains(text, "e.ctrl"),
          "the WheelEvent modifiers are readable");
    check(contains(text, "ClickSource::Accessibility") && contains(text, "PointerKind::Touch"),
          "the click pointerType maps the source and pointer kind to the schema strings");
    check(contains(text, "e.is_primary"), "the LongPressEvent primary flag is readable");
}

std::string payload_error(const Fixture& file) {
    lowering::ModuleLoweringResult lowered = lower(file);
    check(lowered.has_value(), "the handler lowers before codegen refuses its payload form");
    if (!lowered) {
        return {};
    }
    ir::IrModule module = to_module(lowered);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(!generated.has_value(), "the unsupported payload form is refused by codegen");
    if (generated) {
        return {};
    }
    return generated.error().empty() ? std::string() : generated.error().front();
}

// A payload field with no expression form (KeyEvent.code: the scene event carries no physical code
// yet), an unknown payload field and a bare payload record are each refused by a diagnostic that
// names the record and field.
void test_unsupported_payload_fields_are_named() {
    const std::string body = "  const [pressed, setPressed] = useState<bool>(false);\n";
    {
        const Fixture file(
            component(body, "<View onKeyDown={(e: KeyEvent) => "
                            "setPressed(e.code === \"KeyA\")}><Text>{pressed}</Text></View>"),
            nullptr);
        const std::string error = payload_error(file);
        check(contains(error, "TESSERA_CODEGEN_UNSUPPORTED") && contains(error, "KeyEvent") &&
                  contains(error, "`code`"),
              "the KeyEvent.code read names the record and field: " + error);
    }
    {
        const Fixture file(component(body, "<View onClick={(e) => setPressed(e.pressure > 0)}>"
                                           "<Text>{pressed}</Text></View>"),
                           nullptr);
        const std::string error = payload_error(file);
        check(contains(error, "TESSERA_CODEGEN_UNSUPPORTED") && contains(error, "ClickEvent") &&
                  contains(error, "e.pressure"),
              "an unknown payload field names the record and field: " + error);
    }
    {
        const Fixture file(
            component(body, "<View onClick={(e) => setPressed(e)}><Text>{pressed}</Text></View>"),
            nullptr);
        const std::string error = payload_error(file);
        check(contains(error, "TESSERA_CODEGEN_UNSUPPORTED") && contains(error, "ClickEvent"),
              "a bare payload record is refused by name: " + error);
    }
}

// `e.target === e.currentTarget` is the one form of a KeyEvent's nodes, and the capture forms bind
// in the capture phase.
void test_key_target_and_capture() {
    const std::string body = "  const [own, setOwn] = useState<bool>(false);\n";
    const Fixture file(component(body, "<View onKeyDown={(e: KeyEvent) => "
                                       "e.target === e.currentTarget && setOwn(true)} "
                                       "onKeyUpCapture={(e: KeyEvent) => "
                                       "setOwn(e.target !== e.currentTarget)}>"
                                       "<Text>{own}</Text></View>"),
                       nullptr);
    lowering::ModuleLoweringResult lowered = lower(file);
    check(lowered.has_value(), "the key handlers lower");
    if (lowered) {
        const codegen::CodegenResult generated =
            codegen::generate(to_module(lowered), {}, std::nullopt);
        check(generated.has_value(), "the key handlers generate");
        if (generated) {
            const std::string& text = generated->front().text;
            check(contains(text, "(e.at_target)") && contains(text, "(!e.at_target)"),
                  "the comparison reads the payload's target flag");
            check(contains(text, "->bind_capture_event(tessera::ui::EventType::KeyUp, ") &&
                      contains(text, "->bind_event(tessera::ui::EventType::KeyDown, "),
                  "onKeyUpCapture binds the capture phase");
        }
    }
    const Fixture bare(component(body, "<View onKeyDown={(e: KeyEvent) => "
                                       "setOwn(e.target === \"x\")}><Text>{own}</Text></View>"),
                       nullptr);
    check(contains(payload_error(bare), "can only be compared"), "any other use is refused");
}

// Scalar callback payloads (the select/slider `onChange(value: int)` shape) are expressions of
// every action: a service call argument and a condition, not only a setter value. The parameter
// name contains an underscore to pin the scalar/capture distinction (#1239, #1235).
void test_scalar_callback_value_in_service_and_condition() {
    const std::string text =
        "import { useState, useService } from \"tessera\";\n"
        "export type StepProps = { onChange?: (value: int) => void };\n"
        "export function Stepper({ onChange }: StepProps) {\n"
        "  return <Button onClick={() => onChange(3)}><Text>inc</Text></Button>;\n"
        "}\n"
        "export function Host() {\n"
        "  const nav = useService<Navigator>();\n"
        "  const [high, setHigh] = useState<bool>(false);\n"
        "  return <View><Stepper onChange={(next_value: int) => { nav.open(next_value);\n"
        "                                                        setHigh(next_value > 2); }} "
        "/><Text>{high}</Text></View>;\n"
        "}\n";
    const services::ServicesManifest manifest = make_manifest();
    const Fixture file(text, &manifest);
    check(!file.analyzed.has_errors(),
          "the scalar callback handlers analyse: " + file.first_code());
    lowering::ModuleLoweringResult lowered = lower(file);
    check(lowered.has_value(), "the scalar callback handlers lower");
    if (!lowered) {
        return;
    }
    const ir::IrModule module = to_module(lowered);
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value() && !generated->empty(),
          "the scalar callback handlers generate through a service call and a condition");
    if (!generated || generated->empty()) {
        return;
    }
    const std::string& out = generated->front().text;
    check(contains(out, "open(next_value)"), "the scalar payload is a service argument");
    check(contains(out, "next_value > 2"), "the scalar payload is a condition operand");
}

} // namespace

int main() {
    test_payload_record_fields_reach_expressions();
    test_unsupported_payload_fields_are_named();
    test_key_target_and_capture();
    test_scalar_callback_value_in_service_and_condition();
    if (jsx_test::failures == 0) {
        tessera::testing::out() << "payload fields #1235 tests passed\n";
    }
    return jsx_test::failures == 0 ? 0 : 1;
}
