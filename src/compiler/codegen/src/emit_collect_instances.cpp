// SPDX-License-Identifier: MIT

// Component-instance collection (issue #231, docs/design/compiler-node-state.md section 3):
// walks one component's IR tree in pre-order, numbering every `Component` node and labouring
// the deferred forms loudly (conditional/looped instances, component props, instances inside
// list templates). Split out of emit_composition.cpp at its size budget; the emission half
// stays there.

#include "codegen_internal.hpp"
#include "emit_behaviors.hpp"
#include "emit_composition_graph.hpp"
#include "emit_dynamic.hpp"
#include "emit_layout_observe.hpp"
#include "emit_multi_root.hpp"
#include "emit_props.hpp"
#include "emit_services.hpp"
#include "emit_slots.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
bool fail_unsupported(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

const ir::Component* find_component(const ir::IrModule& module, std::string_view id) {
    for (const ir::Component& component : module.components) {
        if (component.id == id) {
            return &component;
        }
    }
    return nullptr;
}

namespace {

bool declares_children(const ir::Component& component) {
    for (const ir::Prop& prop : component.props) {
        if (prop.name == "children" && prop.type == "children") {
            return true;
        }
    }
    return false;
}

// The first-party form components own caller-side controller wiring (form_binding.hpp) that is
// planned per owning component, so a per-item instance of one is deferred (loud diagnostic).
bool form_free(const ir::Component& target) {
    return target.name != "Form" && target.name != "Field";
}

// Appends every `Component` node of the tree to `instances`; false after the first deferred form.
bool collect_instances(const ir::IrModule& module, const ir::Component& owner, const ir::Node& node,
                       unsigned template_ordinal, unsigned& ordinal,
                       std::vector<ComponentInstance>& instances, std::string& error) {
    const unsigned self = ++ordinal;
    if (node.loop) {
        // Issue #1191: a retained inner list's loop does not become the owning template for the
        // instances after it -- they belong to the outer item that owns the retained table, so
        // the outer template ordinal stands (the plan records the retained list on the outer
        // template, dynamically, while this collector only sees the IR).
        if (template_ordinal == 0) {
            template_ordinal = self;
        }
    }
    const bool instance = node.kind == ir::NodeKind::Component;
    if (instance) {
        const ir::Component* target = find_component(module, node.component);
        if (target == nullptr) {
            return fail_unsupported(error, "the component instance `" + node.id +
                                               "` names unknown component `" + node.component +
                                               "`");
        }
        const bool in_template = template_ordinal != 0;
        if (in_template && observes_size(*target, module)) {
            return fail_unsupported(error,
                                    "the component instance `" + node.id +
                                        "` observes its size (`onSizeChange`) and is inside a list "
                                        "template; per-item layout observers are deferred");
        }
        if (in_template && !form_free(*target)) {
            return fail_unsupported(
                error, "the form component instance `" + node.id +
                           "` inside a list template is deferred; a per-item form binding "
                           "needs per-item controller storage");
        }
        const bool takes = component_takes_slots(*target);
        // Props are validated against the target's declared prop records; the errors carry the
        // prop name (docs/specs/component-model-v1.md section 3).
        ComponentInstance entry{self, node.component, target->name, takes, {}};
        entry.template_ordinal = template_ordinal;
        entry.behaviors =
            uses_behaviors(*target) || node_instances_use_behaviors(module, target->root, 1);
        entry.services =
            uses_services(*target) || node_instances_use_services(module, target->root, 1);
        entry.focus = component_uses_focus_actions(*target) ||
                      node_instances_use_focus(module, target->root, 1);
        if (!collect_instance_props(module, owner, node, *target, entry, error) ||
            !check_multi_root_use(module, owner, node, in_template, error)) {
            return false;
        }
        entry.hostless = instance_root_shape(&module, node).multi;
        instances.push_back(std::move(entry));
        for (const ir::Node& child : node.children) {
            if (slot_type(*target, child.slot).empty()) {
                return fail_unsupported(error,
                                        "the component instance `" + node.id + "` fills slot `" +
                                            (child.slot.empty() ? "children" : child.slot) +
                                            "`, but `" + node.component + "` does not declare it");
            }
        }
    }
    for (const ir::Node& child : node.children) {
        if (!collect_instances(module, owner, child, template_ordinal, ordinal, instances, error)) {
            return false;
        }
    }
    if (node.fallback && !collect_instances(module, owner, *node.fallback, template_ordinal,
                                            ordinal, instances, error)) {
        return false;
    }
    if (node.item_template && !collect_instances(module, owner, *node.item_template,
                                                 template_ordinal, ordinal, instances, error)) {
        return false;
    }
    return true;
}

} // namespace

const ir::Component* find_module_component(const ir::IrModule& module, std::string_view id) {
    return find_component(module, id);
}

bool component_takes_children(const ir::Component& component) {
    return declares_children(component);
}

bool collect_component_instances(const ir::IrModule& module, const ir::Component& component,
                                 std::vector<ComponentInstance>& instances, std::string& error) {
    unsigned ordinal = 0;
    return collect_instances(module, component, component.root, 0, ordinal, instances, error);
}

} // namespace tessera::compiler::codegen::internal
