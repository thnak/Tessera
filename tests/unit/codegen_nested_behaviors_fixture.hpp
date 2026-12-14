// SPDX-License-Identifier: MIT

// Hand-built IR for the nested-behavior fixtures (issue #1174), shared by codegen_behaviors_tests
// (which owns the stored goldens through `--write`) and the runtime tests that compile them.

#pragma once

#include "codegen_instances_fixture.hpp"
#include "tessera/compiler/ir/module.hpp"

#include <utility>

namespace nested_fixture {

namespace ir = tessera::compiler::ir;

// `base` is the Pressable module of codegen_behaviors_tests; it is renamed into `Tap`.
// A host that nests the behavior component (issue #1174): the host calls no behavior hook itself,
// yet its seam must forward to the instance.
inline ir::IrModule make_nested_module(ir::IrModule module) {
    module.name = "nested";
    ir::Component& tap = module.components[0];
    tap.id = "comp::Tap";
    tap.component_id = "84";
    tap.name = "Tap";
    ir::Component host;
    host.id = "comp::TapHost";
    host.component_id = "85";
    host.name = "TapHost";
    host.source = instances_fixture::span(0, 1);
    host.root = instances_fixture::node_of(ir::NodeKind::View, "node::1", "711", 10);
    ir::Node instance = instances_fixture::node_of(ir::NodeKind::Component, "node::2", "712", 20);
    instance.component = "comp::Tap";
    host.root.children.push_back(std::move(instance));
    module.components.push_back(std::move(host));
    return module;
}

// A keyed list of nested behavior components plus a conditional one (issue #1174): the instances
// fixture with `Row` renamed `Chip`, a press behavior on its root view and a text that reads its
// output, so the per-item and the static forward paths both compile and run.
inline ir::IrModule make_list_module() {
    ir::IrModule module = instances_fixture::make_instances_module();
    module.name = "livelist";
    ir::Component& page = module.components[0];
    ir::Component& chip = module.components[1];
    page.id = "comp::LiveList";
    page.component_id = "9102";
    page.name = "LiveList";
    chip.id = "comp::Chip";
    chip.component_id = "9101";
    chip.name = "Chip";
    page.root.children[1].component = "comp::Chip";
    page.root.children[2].component = "comp::Chip";
    // Shell's conditional instance names the same component (#1162); follow the rename.
    for (ir::Component& component : module.components) {
        if (component.id == "comp::Shell") {
            component.root.children[0].children[0].component = "comp::Chip";
        }
    }
    chip.refs.push_back(ir::Ref{"ref::target", "target", "node::1", {}});
    ir::Behavior behavior;
    behavior.id = "beh::press";
    behavior.hook = "usePressFeedback";
    behavior.behavior = "press_feedback";
    behavior.targets.push_back("ref::target");
    behavior.outputs.push_back(ir::BehaviorOutput{"pressed", "bool"});
    behavior.outputs.push_back(ir::BehaviorOutput{"hovered", "bool"});
    behavior.outputs.push_back(ir::BehaviorOutput{"focused", "bool"});
    behavior.source = instances_fixture::span(30, 40);
    chip.behaviors.push_back(std::move(behavior));
    ir::Node pressed = instances_fixture::node_of(ir::NodeKind::Text, "node::9", "1109", 90);
    pressed.text = ir::make_ref("beh::press.pressed");
    chip.root.children.push_back(std::move(pressed));
    return module;
}

} // namespace nested_fixture
