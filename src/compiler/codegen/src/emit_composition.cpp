// SPDX-License-Identifier: MIT

// Component composition and the static `Children` slot (docs/specs/ir-v1.md section 3.4,
// docs/design/compiler.md section 11): a `Component` node becomes a host node plus one member of
// the referenced component's struct; the caller's slot content is built by the caller and handed
// to the callee's `build()`. Each instance keeps its own state, so nothing is ever inlined.

#include "codegen_internal.hpp"
#include "emit_behaviors.hpp"
#include "emit_composition_graph.hpp"
#include "emit_dynamic.hpp"
#include "emit_events.hpp"
#include "emit_flow_figure.hpp"
#include "emit_forms.hpp" // also brings in form_binding.hpp
#include "emit_layout_observe.hpp"
#include "emit_multi_root.hpp"
#include "emit_node.hpp"
#include "emit_props.hpp"
#include "emit_services.hpp"
#include "emit_slots.hpp"
#include "emit_stage.hpp"

#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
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
            return fail(error, "the component instance `" + node.id +
                                   "` names unknown component `" + node.component + "`");
        }
        const bool in_template = template_ordinal != 0;
        if (in_template && observes_size(*target, module)) {
            return fail(error, "the component instance `" + node.id +
                                   "` observes its size (`onSizeChange`) and is inside a list "
                                   "template; per-item layout observers are deferred");
        }
        if (in_template && !form_free(*target)) {
            return fail(error, "the form component instance `" + node.id +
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
                return fail(error, "the component instance `" + node.id + "` fills slot `" +
                                       (child.slot.empty() ? "children" : child.slot) + "`, but `" +
                                       node.component + "` does not declare it");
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

bool component_needs_slot_position(const ir::IrModule& module, const ir::Component& component) {
    return slot_needs_position(module, component, "");
}

std::string instance_member(unsigned ordinal) {
    return "child_" + std::to_string(ordinal) + "_";
}

bool collect_component_instances(const ir::IrModule& module, const ir::Component& component,
                                 std::vector<ComponentInstance>& instances, std::string& error) {
    unsigned ordinal = 0;
    return collect_instances(module, component, component.root, 0, ordinal, instances, error);
}

std::vector<std::string> component_includes(const ir::IrModule& module,
                                            const ir::Component& component) {
    std::vector<std::string> names;
    collect_include_names(module, component.root, names);
    if (!collect_stage_nodes(component.root).empty()) {
        names.push_back("tessera/stage/builder"); // ADR-126: the Stage builder
    }
    if (!collect_flow_figure_nodes(component.root).empty()) {
        // ADR-135: the compiled figure, its player and its error type.
        names.push_back("tessera/ui/animation/timeline_player");
        names.push_back("tessera/ui/figure/flow_figure");
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

bool reject_component_cycle(const ir::IrModule& module, std::string& error) {
    std::vector<int> color(module.components.size(), 0);
    for (std::size_t i = 0; i < module.components.size(); ++i) {
        if (!visit_reference(module, i, color, error)) {
            return true;
        }
    }
    return false;
}

namespace {

// One caller-owned slot child. A conditional child is stored in its branch ownership slot (the
// owner's apply walk attaches it inside the callee's Slot parent, #1171); a list template is built
// by its apply_list_<n>() and attached by the same walk (#1179); any other child joins the slot
// vector the callee's build() attaches.
bool emit_slot_child(CppWriter& writer, const ir::Node& child, NodeEmitState& state,
                     unsigned host_ordinal, const std::string& slot, const FormFieldBinding* form,
                     bool& first_child, std::string& error) {
    if (child.kind == ir::NodeKind::Slot) {
        // ADR-131: this component's own slot forwarded as slot content. Its nodes are the outer
        // caller's; they move into the callee's slot list as they are.
        writer.line("// " + child.id + " forwards " +
                    (child.name.empty() ? std::string("children") : child.name) +
                    " into the callee's slot");
        writer.open("for (auto& slot_node : " + slot_ident(child.name) + ")");
        writer.line(slot + ".push_back(std::move(slot_node));");
        writer.close("");
        ++state.next_id;
        ++state.next_var;
        return true;
    }
    const unsigned child_ordinal = state.next_id;
    const DynamicChildKind kind = state.plan != nullptr
                                      ? state.plan->child_kind(host_ordinal, child_ordinal)
                                      : DynamicChildKind::Static;
    if (kind == DynamicChildKind::List) {
        const ListTemplate* list =
            state.plan != nullptr ? state.plan->list(child_ordinal) : nullptr;
        if (list == nullptr) {
            return fail(error, "the list template `" + child.id + "` is missing from the plan");
        }
        if (!state.item_out.empty()) {
            // Issue #1191: inside an item builder the list is retained per outer item. It builds
            // nothing here; the retained walk reconciles it inside the callee's Slot parent.
            writer.line("// " + child.id +
                        " is a retained list template in slot content (#1191): "
                        "apply_slot_list_" +
                        std::to_string(child_ordinal) +
                        "() reconciles it per outer item inside the callee");
            state.next_id = list->subtree_end;
            state.next_var = list->subtree_end;
            return true;
        }
        writer.line("// " + child.id + " is a list template in slot content: apply_list_" +
                    std::to_string(child_ordinal) + "() attaches its items inside the callee");
        state.next_id = list->subtree_end;
        state.next_var = list->subtree_end;
        return true;
    }
    std::string child_variable;
    if (instance_root_shape(state.module, child).multi) {
        // ADR-133: a multi-root instance appends its roots to a holder, and they join the slot in
        // order. Its root count is fixed here (check_multi_root_use), so nothing records it.
        const std::string holder = "roots_" + std::to_string(child_ordinal);
        writer.line("// " + child.id + " is a multi-root instance: its roots join the slot");
        writer.line("auto " + holder + " = std::make_unique<tessera::ui::Node>();");
        const std::string outer = state.parent_variable;
        state.parent_variable = holder;
        const bool built = emit_node(writer, child, state, child_variable, error);
        state.parent_variable = outer;
        if (!built) {
            return false;
        }
        writer.open("while (!" + holder + "->children().empty())");
        writer.line(slot + ".push_back(" + holder + "->remove_child(*" + holder +
                    "->children().front()));");
        writer.close("");
        return true;
    }
    if (!emit_node(writer, child, state, child_variable, error)) {
        return false;
    }
    if (form != nullptr && first_child) {
        first_child = false;
        writer.line("this->" + form_field_member(form->form_ordinal, form->symbol, "widget") +
                    " = " + child_variable + ".get();");
        if (form->text_widget) {
            writer.line(child_variable + "->bind_event(tessera::ui::EventType::TextChange, &" +
                        form_field_adapter(form->form_ordinal, form->symbol) + ", this);");
            emit_form_slot_widget_editor(writer, child_variable, child, *form);
        }
    }
    if (kind == DynamicChildKind::Conditional) {
        if (state.item_out.empty()) {
            writer.line("this->" + branch_member(child_ordinal, "owned_") + " = std::move(" +
                        child_variable + ");");
        } else {
            writer.line(state.item_out + ".branch_" + std::to_string(child_ordinal) +
                        "_owned = std::move(" + child_variable + ");");
        }
        return true;
    }
    writer.line(slot + ".push_back(std::move(" + child_variable + "));");
    return true;
}

} // namespace

bool emit_component_node(CppWriter& writer, const ir::Node& node, NodeEmitState& state,
                         std::string& variable, std::string& error) {
    if (state.module == nullptr) {
        return fail(error, "component composition needs the module; this is an internal error");
    }
    const ir::Component* target = find_component(*state.module, node.component);
    if (target == nullptr) {
        return fail(error, "the component instance (`" + node.id + "`) names unknown component `" +
                               node.component + "`");
    }
    // A conditional instance keeps its instance in a branch slot: the host node this function
    // returns is stored by the owner's child walk instead of attached
    // (docs/design/compiler-node-state.md section 2). The instance itself is built, mounted and
    // updated exactly once. Inside an item builder, a `loop` on this node is the template marker
    // and belongs to `build_item_<n>`, not to the instance.
    if (node.loop && state.item_out.empty()) {
        return fail(error, "a looped component instance (`" + node.id +
                               "`) is deferred; wrap the element in a container");
    }
    if (!node.style.empty()) {
        return fail(error, "a Component node carries props, not style (`" + node.id + "`)");
    }
    const bool takes = component_takes_slots(*target);
    for (const ir::Node& child : node.children) {
        if (slot_type(*target, child.slot).empty()) {
            return fail(error, "the component instance `" + node.id + "` fills slot `" +
                                   (child.slot.empty() ? "children" : child.slot) + "`, but `" +
                                   node.component + "` does not declare it");
        }
    }
    // One caller vector per callee slot, handed to build() in the callee's parameter order.
    const std::vector<SlotParam> params = slot_params(*target);
    const auto build_args = [&](unsigned at) {
        std::string args;
        for (const SlotParam& param : params) {
            args += ", std::move(" + caller_slot_vector(at, param.name) + ")";
        }
        return args;
    };
    // A slot host that fills named slots walks each slot under its own parent, so its group parent
    // only marks the instance as built (ADR-131).
    const auto fills_named = [](const DynamicGroup& group) {
        return std::any_of(group.children.begin(), group.children.end(),
                           [](const DynamicChild& child) { return !child.slot_name.empty(); });
    };
    std::string id = node_id_text(node, state, error);
    if (!error.empty()) {
        return false;
    }
    const unsigned ordinal = state.next_var;
    variable = "node_" + std::to_string(state.next_var++);
    // ADR-133: a multi-root instance has no host node. Its build() appends the roots to the node
    // whose child loop is running (or a slot holder), and check_multi_root_use already refused
    // the forms that would need a node of its own.
    const bool hostless = instance_root_shape(state.module, node).multi;
    if (hostless && state.parent_variable.empty()) {
        return fail(error, "the multi-root instance `" + node.id + "` has no parent to join");
    }
    const std::string into = hostless ? state.parent_variable : variable;
    const std::string host_ptr = hostless ? "&*" + state.parent_variable : variable + ".get()";
    if (hostless) {
        writer.line("// " + node.id + " (\"" + node.component +
                    "\" instance, multi-root: its roots join " + into + ", ADR-133)");
    } else {
        writer.line("// " + node.id + " (\"" + node.component +
                    "\" instance, slot children: " + std::to_string(node.children.size()) + ")");
        writer.line("auto " + variable + " = std::make_unique<tessera::ui::Node>(" + id + ");");
        writer.line(variable + "->set_element_kind(\"Component\");");
        // The component name types the host for selector matching: the host side of a `::part()`
        // selector names the component (`Button::part(label)`, stylesheet-v1 section 6.3).
        writer.line(variable + "->set_component_name(\"" + target->name + "\");");
        // ADR-136: the host is `display: contents` by default in the cascade; a size-observing
        // root needs no exemption (the observer reads the root's own box).
    }
    if (!node.automation_id.empty()) {
        unsigned long long automation = 0;
        const char* begin = node.automation_id.data();
        const auto parsed = std::from_chars(begin, begin + node.automation_id.size(), automation);
        if (parsed.ec != std::errc{} || parsed.ptr != begin + node.automation_id.size()) {
            return fail(error, "node `" + node.id + "` has a non-numeric automationId `" +
                                   node.automation_id + "`");
        }
        writer.line(variable + "->set_automation_id(" + std::to_string(automation) + "ull);");
    }
    for (const ir::Ref& ref : state.component.refs) {
        if (ref.target == node.id) {
            if (!state.item_out.empty()) {
                return fail(error, "a `useRef` target (`" + ref.id +
                                       "`) on a component instance inside a list template is "
                                       "deferred; one ref cannot name every item's instance");
            }
            writer.line("this->" + member_name(ref.id) + " = " + variable + ".get();");
        }
    }
    if (!state.item_out.empty()) {
        // Per-item instance (docs/design/compiler-node-state.md section 3): the item record owns
        // it, so its state lives as long as the item key does. Props are the callee's build inputs,
        // so they are assigned before build(); a callback lambda captures `this`, the item's owner.
        const std::string field = state.item_out + ".child_" + std::to_string(ordinal);
        const ComponentInstance* collected = nullptr;
        if (state.instances != nullptr) {
            for (const ComponentInstance& candidate : *state.instances) {
                if (candidate.ordinal == ordinal) {
                    collected = &candidate;
                    break;
                }
            }
        }
        if (collected == nullptr) {
            return fail(error, "the component instance `" + node.id +
                                   "` is missing from the collected instances; this is an internal "
                                   "codegen error");
        }
        writer.line(field + " = std::make_unique<" + target->name + ">();");
        if (state.locals == nullptr) {
            return fail(error, "a per-item instance needs the item builder locals");
        }
        if (!emit_item_instance_props(writer, state.component, *collected, state.item_out, field,
                                      *state.locals, true, error)) {
            return false;
        }
        // Distinct ids per item and per instance, as for a static instance (issue #295); the host
        // id includes the item index.
        writer.line(field + "->node_id_base_ = " + id + " * tessera::ui::kNodeIdBaseStride;");
        // The caller's slot content for this item (#1176): nodes built in item mode, so text that
        // reads the loop variables lands in the item record's text sites, handed to the callee's
        // build() exactly like a static instance's slot.
        if (takes) {
            for (const SlotParam& param : params) {
                writer.line("std::vector<std::unique_ptr<tessera::ui::Node>> " +
                            caller_slot_vector(ordinal, param.name) + ";");
            }
            bool no_form = false;
            for (const ir::Node& child : node.children) {
                if (!emit_slot_child(writer, child, state, ordinal,
                                     caller_slot_vector(ordinal, child.slot), nullptr, no_form,
                                     error)) {
                    return false;
                }
            }
            writer.line(field + "->build(*" + into + build_args(ordinal) + ");");
            if (const DynamicGroup* group =
                    state.plan != nullptr ? state.plan->group(ordinal) : nullptr;
                group != nullptr && group->slot_host) {
                writer.line(state.item_out + ".group_parent_" + std::to_string(ordinal) + " = " +
                            (fills_named(*group) ? host_ptr : field + "->slot_parent()") + ";");
            }
        } else {
            writer.line(field + "->build(*" + into + ");");
        }
        // Lifecycle and the update scheduler follow the owner: an item created after the owner was
        // mounted starts mounted, and its ticket joins the scheduler the owner was given.
        writer.line("if (this->mounted_) {");
        writer.indent += 1;
        if (collected->services) {
            // The context mount(context) was given (#1216): the item resolves its services too.
            writer.line("tessera::appfw::mount_child(*" + field + ", this->mount_context_);");
        } else {
            writer.line(field + "->mount();");
        }
        writer.indent -= 1;
        writer.line("}");
        writer.line("if (this->scheduler_ != nullptr) {");
        writer.indent += 1;
        writer.line(field + "->attach_scheduler(*this->scheduler_);");
        writer.indent -= 1;
        writer.line("}");
        if (collected->behaviors) {
            // An item created after the owner attached its behaviors joins through the stored
            // router (issue #1174).
            writer.line("if (this->behavior_router_ != nullptr) {");
            writer.indent += 1;
            writer.line(field + "->attach_behaviors(*this->behavior_router_);");
            writer.indent -= 1;
            writer.line("}");
        }
        if (hostless) {
            variable.clear(); // the roots are already in the parent
        }
        return true;
    }
    // The caller's slot content: nodes owned by the caller, attached by the callee at its Slot. A
    // component that declares no `children` still gets its vector, so the build() call is uniform.
    const std::string slot = caller_slot_vector(ordinal, "");
    writer.line("std::vector<std::unique_ptr<tessera::ui::Node>> " + slot + ";");
    for (const SlotParam& param : params) {
        if (!param.name.empty()) {
            writer.line("std::vector<std::unique_ptr<tessera::ui::Node>> " +
                        caller_slot_vector(ordinal, param.name) + ";");
        }
    }
    // A Field bound to a Form controller records its first slot node for focus-first-invalid and,
    // for a text widget, binds the generated edit adapter that routes the committed text change
    // into the controller (form_binding.hpp).
    const FormFieldBinding* form_field =
        state.forms == nullptr ? nullptr : state.forms->field(ordinal);
    bool first_child = true;
    for (const ir::Node& child : node.children) {
        if (!emit_slot_child(writer, child, state, ordinal, caller_slot_vector(ordinal, child.slot),
                             form_field, first_child, error)) {
            return false;
        }
    }
    const std::string member = instance_member(ordinal);
    // Every instance would build the same baked NodeIds; the host's unique id seeds the base (issue
    // #295).
    writer.line("this->" + member + ".node_id_base_ = " + id +
                " * tessera::ui::kNodeIdBaseStride;");
    if (takes) {
        writer.line("this->" + member + ".build(*" + into + build_args(ordinal) + ");");
        // The callee's provider over its slot reaches this slot content through one sink per
        // context (issue #1170); the first delivery happens at registration.
        emit_slot_context_hookup(writer, *state.module, node, ordinal, *target);
    } else {
        writer.line("this->" + member + ".build(*" + into + ");");
    }
    // The intermediate's half (issue #1187 item 2): register this instance in the owner's sinks.
    if (state.item_out.empty() && state.instances != nullptr) {
        emit_forward_hookup(writer, *state.module, ordinal, *target, state.component,
                            *state.instances);
    }
    if (const DynamicGroup* group = state.plan != nullptr ? state.plan->group(ordinal) : nullptr;
        group != nullptr && group->slot_host) {
        writer.line("this->children_parent_" + std::to_string(ordinal) + "_ = " +
                    (fills_named(*group) ? host_ptr : "this->" + member + ".slot_parent()") + ";");
    }
    if (hostless) {
        variable.clear(); // the roots are already in the parent
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
