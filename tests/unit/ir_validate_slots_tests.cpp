// SPDX-License-Identifier: MIT

// The IR rules of named and indexed slots (ADR-131, docs/specs/ir-v1-slots.md section 3): each
// mutation of the lowered `slots_fixture.hpp` module breaks one rule and must report exactly the
// listed diagnostics. The unmutated module is valid.

#include "lowering_module_test_util.hpp"
#include "slots_fixture.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;
bool g_verbose = false;

std::optional<ir::IrModule> fresh() {
    Project project;
    project.add(parse_file("ui/Shell.tsx", slots_fixture::kShell));
    project.add(parse_file("ui/Switcher.tsx", slots_fixture::kSwitcher));
    project.add(parse_file("ui/Wrap.tsx", slots_fixture::kWrap));
    project.add(parse_file("ui/Page.tsx", slots_fixture::kPage));
    auto result = project.lower("slots");
    if (!result) {
        check(false, "the fixture lowers: " + first_message(result));
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "slots-ir").has_value(), "identity assigns");
    return module;
}

ir::Component& component(ir::IrModule& module, std::string_view name) {
    for (ir::Component& entry : module.components) {
        if (entry.name == name) {
            return entry;
        }
    }
    return module.components.front();
}

ir::Node* find(ir::Node& node, const std::function<bool(const ir::Node&)>& test) {
    if (test(node)) {
        return &node;
    }
    for (ir::Node& child : node.children) {
        if (ir::Node* found = find(child, test)) {
            return found;
        }
    }
    return nullptr;
}

ir::Node& slot_named(ir::IrModule& module, std::string_view owner, std::string_view name) {
    ir::Node* found = find(component(module, owner).root, [&](const ir::Node& node) {
        return node.kind == ir::NodeKind::Slot && node.name == name;
    });
    return found != nullptr ? *found : component(module, owner).root;
}

ir::Node& instance_of(ir::IrModule& module, std::string_view owner, std::string_view target) {
    ir::Node* found = find(component(module, owner).root, [&](const ir::Node& node) {
        return node.kind == ir::NodeKind::Component && node.component == target;
    });
    return found != nullptr ? *found : component(module, owner).root;
}

std::string codes(const ir::IrModule& module) {
    std::string out;
    for (const ir::IrDiagnostic& diagnostic : ir::validate(module)) {
        out += diagnostic.code + ";";
        if (g_verbose) {
            tessera::testing::err() << "  " << diagnostic.message << "\n";
        }
    }
    return out;
}

void expect(std::string_view what, const std::function<void(ir::IrModule&)>& mutate,
            std::string_view expected) {
    std::optional<ir::IrModule> module = fresh();
    if (!module) {
        return;
    }
    mutate(*module);
    check_eq(codes(*module), std::string(expected), std::string(what));
}

constexpr std::string_view kSlot = "TESSERA_IR_SLOT;";

void test_rules() {
    expect("the fixture", [](ir::IrModule&) {}, "");
    expect(
        "a slot prop with a default",
        [](auto& m) { component(m, "Shell").props[0].default_value = ir::make_literal(true); },
        kSlot);
    expect(
        "a Slot naming no slot prop",
        [](auto& m) { slot_named(m, "Shell", "header").name = "nope"; }, kSlot);
    expect(
        "an index on a named slot",
        [](auto& m) { slot_named(m, "Shell", "footer").slot_index = ir::make_literal(1); }, kSlot);
    expect(
        "an indexed slot placed without an index",
        [](auto& m) { slot_named(m, "Switcher", "panels").slot_index.reset(); }, kSlot);
    expect(
        "a string index",
        [](auto& m) {
            slot_named(m, "Switcher", "panels").slot_index = ir::make_literal(std::string("0"));
        },
        kSlot);
    expect(
        "a named slot placed twice",
        [](auto& m) { slot_named(m, "Shell", "footer").name = "header"; }, kSlot);
    expect(
        "content for a slot the callee lacks",
        [](auto& m) { instance_of(m, "Page", "comp::Shell").children[0].slot = "nope"; }, kSlot);
    expect(
        "a conditional entry of an element list",
        [](auto& m) {
            instance_of(m, "Page", "comp::Switcher").children[0].condition = ir::make_literal(true);
        },
        kSlot);
    expect(
        "a value for an element list",
        [](auto& m) {
            instance_of(m, "Page", "comp::Switcher")
                .props.emplace("panels", ir::make_literal(true));
        },
        kSlot);
    expect(
        "a non-bool presence literal",
        [](auto& m) {
            instance_of(m, "Page", "comp::Shell").props["footer"] = ir::make_literal(1);
        },
        kSlot);
    expect(
        "named content without its presence",
        [](auto& m) { instance_of(m, "Page", "comp::Shell").props.erase("footer"); }, kSlot);
    expect(
        "a forwarded Slot beside a conditional",
        [](auto& m) {
            instance_of(m, "Wrap", "comp::Shell").children[1].condition = ir::make_literal(true);
        },
        kSlot);
    expect(
        "a slot attribute outside slot content",
        [](auto& m) { component(m, "Shell").root.children[1].slot = "header"; }, kSlot);
    expect(
        "a slot name on a View",
        [](auto& m) { component(m, "Shell").root.children[1].name = "header"; },
        "TESSERA_IR_MALFORMED;");
    expect(
        "state of a slot type",
        [](auto& m) {
            component(m, "Page").state[0].type = "element";
            component(m, "Page").state[0].initial = ir::make_literal(false);
        },
        kSlot);
    expect(
        "an indexed Slot written as slot content",
        [](auto& m) {
            ir::Node& entry = instance_of(m, "Page", "comp::Switcher").children[0];
            ir::Node replacement;
            replacement.kind = ir::NodeKind::Slot;
            replacement.id = entry.id;
            replacement.ui_id = entry.ui_id;
            replacement.source = entry.source;
            replacement.name = "tab";
            replacement.slot = "panels";
            replacement.slot_index = ir::make_literal(0);
            entry = std::move(replacement);
        },
        // Page declares no `tab` list, so the name and the index are reported too.
        "TESSERA_IR_SLOT;TESSERA_IR_SLOT;TESSERA_IR_SLOT;");
}

} // namespace

int main(int argc, char**) {
    g_verbose = argc > 1;
    test_rules();
    return finish("ir validate slots tests");
}
