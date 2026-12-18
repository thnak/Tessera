// SPDX-License-Identifier: MIT
//
// The hook provider contract (issue #1559): every behavior hook of the built-in manifest names an
// engine behavior the registry builds and codegen can wire, and every registered behavior is
// reachable from a manifest hook. The manifest, the engine registry and codegen's provider table
// are one contract; a behavior added to one without the others fails here rather than emitting a
// hook that silently does nothing.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/jsx/hook_manifest.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/registry.hpp"

#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace jsx = tessera::compiler::jsx;
namespace ir = tessera::compiler::ir;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string read_manifest() {
    std::ifstream file(TESSERA_HOOKS_MANIFEST, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

ir::SourceSpan span() {
    ir::SourceSpan value;
    value.file = "ui/Provider.tsx";
    value.offset = 1;
    value.length = 3;
    value.line = 1;
    value.column = 3;
    value.end_line = 1;
    value.end_column = 6;
    return value;
}

ir::Node node_of(ir::NodeKind kind, std::string id, std::string ui_id) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = span();
    return node;
}

// The smallest component declaring one behavior: enough for codegen to emit the provider header
// and attach wiring, so a successful generation proves codegen knows the provider.
ir::IrModule behavior_module(const std::string& provider) {
    ir::IrModule module;
    module.name = "provider";
    ir::Component component;
    component.id = "comp::Provider";
    component.component_id = "91";
    component.name = "Provider";
    component.source = span();
    component.refs.push_back(ir::Ref{"ref::target", "target", "node::1", {}});
    ir::Behavior behavior;
    behavior.id = "beh::probe";
    behavior.hook = "useProbe";
    behavior.behavior = provider;
    behavior.targets.push_back("ref::target");
    if (provider == "deferred_value") {
        ir::Prop prop;
        prop.name = "value";
        prop.type = "int";
        prop.default_value = ir::make_literal(std::int64_t{0});
        component.props.push_back(std::move(prop));
        ir::BehaviorArg arg;
        arg.name = "value";
        arg.expr = std::move(*ir::make_ref("prop::value"));
        behavior.args.push_back(std::move(arg));
        behavior.outputs.push_back(ir::BehaviorOutput{"value", "int"});
    } else {
        behavior.outputs.push_back(ir::BehaviorOutput{"pressed", "bool"});
    }
    behavior.source = span();
    component.behaviors.push_back(std::move(behavior));
    component.root = node_of(ir::NodeKind::View, "node::1", "901");
    module.components.push_back(std::move(component));
    return module;
}

void test_manifest_and_registry_agree() {
    const std::optional<jsx::HookManifest> manifest = jsx::parse_hook_manifest(read_manifest());
    check(manifest.has_value(), "the built-in hook manifest parses");
    if (!manifest) {
        return;
    }
    std::size_t behavior_hooks = 0;
    for (const jsx::HookEntry& hook : manifest->hooks) {
        if (hook.lowering != jsx::HookLoweringKind::Behavior) {
            continue;
        }
        ++behavior_hooks;
        check(tessera::ui::behavior::is_registered(hook.provider),
              "manifest hook `" + hook.name + "` names registered behavior `" + hook.provider +
                  "`");
        const codegen::CodegenResult generated = codegen::generate(behavior_module(hook.provider));
        check(generated.has_value(), "codegen wires manifest behavior `" + hook.provider + "`: " +
                                         (generated                   ? std::string("ok")
                                          : generated.error().empty() ? std::string("empty error")
                                                                      : generated.error().front()));
    }
    const auto entries = tessera::ui::behavior::registry();
    check(behavior_hooks == entries.size(),
          "the manifest behavior set and the engine registry have the same size");
    for (const tessera::ui::behavior::Registration& entry : entries) {
        bool listed = false;
        for (const jsx::HookEntry& hook : manifest->hooks) {
            if (hook.lowering == jsx::HookLoweringKind::Behavior && hook.provider == entry.name) {
                listed = true;
                break;
            }
        }
        check(listed,
              "registered behavior `" + std::string(entry.name) + "` is named by a manifest hook");
    }
}

// The codegen provider table is the compile-time half of pay-for-use (#1559): a behavior name
// the engine does not know is TESSERA_BEHAVIOR_UNKNOWN at generation time, never a generated
// attach that fails silently at run time.
void test_unknown_behavior_provider_is_rejected() {
    ir::IrModule module = behavior_module("no_such_behavior");
    const codegen::CodegenResult result = codegen::generate(module);
    check(!result.has_value(), "an unknown behavior name fails generation");
    if (result) {
        return;
    }
    const std::string error = result.error().empty() ? std::string() : result.error().front();
    check(error.find("TESSERA_BEHAVIOR_UNKNOWN") != std::string::npos,
          "the unknown behavior is TESSERA_BEHAVIOR_UNKNOWN: " + error);
    check(error.find("no_such_behavior") != std::string::npos, "the diagnostic names the provider");
}

} // namespace

int main() {
    test_manifest_and_registry_agree();
    test_unknown_behavior_provider_is_rejected();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "hook provider manifest: ok\n";
    return 0;
}
