// SPDX-License-Identifier: MIT
//
// A behavior output used as an effect dependency (ADR-144, behavior-hooks-v1.md section 5,
// issue #1890): the dependency lowers to `beh::<name>.<field>`, validates, and the generated deps
// hash reads the generated output accessor instead of a state cell.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

ir::SourceSpan span(std::uint32_t offset, std::uint32_t length) {
    ir::SourceSpan value;
    value.file = "ui/Pressable.tsx";
    value.offset = offset;
    value.length = length;
    value.line = 1;
    value.column = 3;
    value.end_line = 1;
    value.end_column = 3 + length;
    return value;
}

ir::Node node_of(ir::NodeKind kind, std::string id, std::string ui_id, std::uint32_t offset) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = span(offset, 3);
    return node;
}

ir::IrModule make_module() {
    ir::IrModule module;
    module.name = "pressable";
    ir::Component component;
    component.id = "comp::Pressable";
    component.component_id = "81";
    component.name = "Pressable";
    component.source = span(0, 1);
    component.refs.push_back(ir::Ref{"ref::target", "target", "node::1", {}});
    ir::Behavior behavior;
    behavior.id = "beh::press";
    behavior.hook = "usePressFeedback";
    behavior.behavior = "press_feedback";
    behavior.targets.push_back("ref::target");
    behavior.outputs.push_back(ir::BehaviorOutput{"pressed", "bool"});
    behavior.source = span(30, 40);
    component.behaviors.push_back(std::move(behavior));
    component.root = node_of(ir::NodeKind::View, "node::1", "701", 50);
    ir::Handler handler;
    handler.id = "handler::1";
    handler.source = span(64, 4);
    component.handlers.push_back(std::move(handler));
    ir::Effect effect;
    effect.id = "effect::on_pressed";
    effect.deps.push_back("beh::press.pressed");
    effect.handler = "handler::1";
    effect.source = span(70, 12);
    component.effects.push_back(std::move(effect));
    module.components.push_back(std::move(component));
    return module;
}

void test_behavior_output_effect_dependency() {
    const ir::IrModule module = make_module();
    std::string codes;
    for (const ir::IrDiagnostic& diagnostic : ir::validate(module)) {
        codes += diagnostic.code + ":" + diagnostic.message + "; ";
    }
    check(codes.empty(), "the behavior output effect dependency is valid IR: " + codes);
    const codegen::CodegenResult result = codegen::generate(module);
    check(result.has_value(),
          "the fixture generates: " + (result ? std::string() : result.error().front()));
    if (!result) {
        return;
    }
    for (const codegen::GeneratedFile& file : *result) {
        if (file.path != "Pressable.g.hpp") {
            continue;
        }
        check(contains(file.text, "effect_hash(hash, component.beh_press_pressed())"),
              "the deps hash reads the generated behavior output accessor");
        return;
    }
    check(false, "the base header was generated");
}

} // namespace

int main() {
    test_behavior_output_effect_dependency();
    if (failures != 0) {
        tessera::testing::err() << "codegen_behavior_output: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "codegen_behavior_output: ok\n";
    return 0;
}
