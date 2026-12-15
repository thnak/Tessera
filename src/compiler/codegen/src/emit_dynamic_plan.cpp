// SPDX-License-Identifier: MIT

// Collection and validation of the dynamic child forms: conditional branches and keyed list
// templates (docs/design/compiler.md section 11). The walk uses the same pre-order ordinal
// numbering as emit_node, counting template subtrees so ids, dynamic-text order and item ids agree.

#include "emit_dynamic.hpp"
#include "emit_dynamic_plan_util.hpp"
#include "emit_dynamic_plan_walk.hpp"
#include "emit_multi_root.hpp"
#include "emit_virtual.hpp"
#include "interpolation.hpp"
#include "painted_text.hpp"
#include "value_ops.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Small helpers live in emit_dynamic_plan_util.cpp so this file stays the plan walk itself.
using plan_detail::declared_field_type;
using plan_detail::fail;
using plan_detail::list_element_type;
using plan_detail::loop_source_type;
using plan_detail::mentions_loop_local;
using plan_detail::reserved_loop_local;
using plan_detail::starts_with;

bool PlanWalk::walk(const ir::Node& node, unsigned parent_ordinal, bool is_root,
                    bool is_virtual_template_root) {
    const unsigned self = ++ordinal;
    plan.max_ordinal = self;
    switch (node.kind) {
    case ir::NodeKind::CustomElement:
        return fail(error, "`" + std::string(ir::node_kind_name(node.kind)) +
                               "` nodes are deferred (custom elements are a later codegen slice)");
    case ir::NodeKind::VirtualList:
    case ir::NodeKind::VirtualGrid:
        if (node.condition) {
            return fail(error, "a virtual collection (`" + node.id +
                                   "`) cannot be conditional; wrap it in a container");
        }
        if (node.loop) {
            return fail(error, "a virtual collection (`" + node.id +
                                   "`) is not itself looped; its item template carries the loop");
        }
        if (!collect_virtual_collection(node, self)) {
            return false;
        }
        break;
    case ir::NodeKind::Component:
        // Composition is emitted elsewhere; a conditional instance rides the branch-slot path
        // (compiler-node-state.md 2), a template instance the item record (3). A node that carries
        // the loop is the template root (a virtual item template root is told apart by the flag).
        // Issue #1191: a looped instance inside a template is accepted only as the retained
        // per-item slot-list shape below (a list template that is itself a component instance in
        // another per-item instance's slot); every other nested loop keeps the rejection.
        if (node.loop && in_template && !is_virtual_template_root && slot_hosts.empty()) {
            return fail(error, "a nested list template (`" + node.id +
                                   "`) is deferred (#1191); v1 generates one list level per "
                                   "template. Move the inner list into an element outside the "
                                   "template, or into its own component");
        }
        break;
    case ir::NodeKind::Overlay:
        // ADR-081: the content root belongs to the host, one per entry, and the element draws
        // nothing where it is written, so it needs a parent and is not repeated.
        if (is_root || in_template || node.condition || node.loop) {
            return fail(error, "an Overlay (`" + node.id +
                                   "`) is a static child of a container: not the component root, "
                                   "not conditional and not inside a list template");
        }
        if (node.children.size() != 1 || node.children.front().condition ||
            node.children.front().loop) {
            return fail(error, "an Overlay (`" + node.id + "`) has one static child element");
        }
        plan.overlays.push_back(OverlaySite{self, &node});
        break;
    case ir::NodeKind::Stage:
        if (in_template || node.condition || node.loop) {
            return fail(error, "a Stage (`" + node.id + "`) cannot be conditional or in a list");
        }
        plan.stages.push_back(StageSite{self, static_cast<unsigned>(plan.stages.size()), &node});
        break;
    case ir::NodeKind::FlowFigure:
        if (in_template || node.condition || node.loop) {
            return fail(error,
                        "a FlowFigure (`" + node.id + "`) cannot be conditional or in a list");
        }
        plan.flow_figures.push_back(
            FlowFigureSite{self, static_cast<unsigned>(plan.flow_figures.size()), &node});
        break;
    case ir::NodeKind::Slot:
        if (is_root || node.condition || node.loop) {
            return fail(error, "a Slot (`" + node.id + "`) is not the root, conditional or looped");
        }
        plan.has_conditionals = plan.has_conditionals || node.slot_index != nullptr; // ADR-131
        break;
    default:
        break;
    }
    const bool collection =
        node.kind == ir::NodeKind::VirtualList || node.kind == ir::NodeKind::VirtualGrid;
    if (node.item_template != nullptr && !collection) {
        return fail(error, "only VirtualList and VirtualGrid have an itemTemplate");
    }
    if (is_root && node.condition) {
        return fail(error, "the component root cannot be a conditional branch; wrap the condition "
                           "in a container element");
    }
    if (is_root && node.loop) {
        return fail(error, "the component root cannot be a loop template; wrap the list in a "
                           "container element");
    }
    // A retained per-item slot list (#1191) registers against the outer template, so its metadata
    // and text sites land in the inner table with both loop locals visible. Any other loop node
    // inside a template is a nested template and fails in validate_template_node right after.
    const bool slot_list_node =
        node.loop.has_value() && in_template && !slot_hosts.empty() && !is_virtual_template_root;
    if (slot_list_node) {
        const SlotHost& host = slot_hosts.back();
        // Only a list directly in the slot content (the host is its parent) of the template-root
        // instance is retained; a list wrapped in an element inside the slot is the ordinary
        // nested template the issue leaves rejected.
        if (!host.is_template_root || parent_ordinal != host.ordinal ||
            plan.lists[current_list].is_virtual) {
            return fail(error, "a nested list template (`" + node.id +
                                   "`) is deferred (#1191); only a list directly in the slot of "
                                   "the template's own instance is retained per item. Move the "
                                   "inner list into an element outside the template, or into "
                                   "its own component");
        }
        if (!collect_slot_list(node, self, parent_ordinal, host)) {
            return false;
        }
    } else if (node.loop && !is_virtual_template_root &&
               !collect_template(node, self, parent_ordinal)) {
        return false;
    }
    if ((in_template || node.loop) && !validate_template_node(node, self, node.loop.has_value())) {
        return false;
    }
    // ADR-067 item 2: a Suspense boundary is a static node, so it is not a dynamic child of its own
    // parent; its *own* child set is the one that swaps. The fallback subtree is walked right after
    // the content subtree, which is the order emit_node emits them in, so every later ordinal stays
    // aligned with the other collectors.
    std::size_t suspense_index = 0;
    const bool suspense = node.kind == ir::NodeKind::Suspense;
    if (suspense) {
        SuspenseSite site;
        site.ordinal = self;
        site.read_count = 1; // the spike's one suspending read of the fake resource
        suspense_index = plan.suspenses.size();
        plan.suspenses.push_back(site);
    }
    if (node.condition) {
        // A condition inside a template reads the loop item/index (docs/design/compiler-node-state
        // .md section 4), so the check sees the enclosing template's locals.
        LocalBindings locals;
        if (in_template && current_list < plan.lists.size()) {
            const ListTemplate& owner = plan.lists[current_list];
            locals.push_back(LocalBinding{owner.item, owner.item, owner.element_type});
            if (!owner.index.empty()) {
                locals.push_back(
                    LocalBinding{owner.index, "static_cast<int>(tessera_index)", "int"});
            }
        }
        const ExprEmission condition = emit_expr(*node.condition, component, locals);
        if (!condition.error.empty()) {
            return fail(error, "the condition of `" + node.id + "`: " + condition.error);
        }
        if (!printable_text_expression(*node.condition, component, records, locals)) {
            return fail(error, "the condition of `" + node.id + "` has no printable C++ type");
        }
        plan.has_conditionals = true;
    }
    // Record the dynamic children in IR order before recursing (ordinals are filled in as the walk
    // reaches them). A template root's child set is per item: the group belongs to its template.
    DynamicGroup group;
    group.parent_ordinal = self;
    group.template_ordinal = node.loop ? self : (in_template ? template_ordinal : 0);
    group.slot_host = node.kind == ir::NodeKind::Component;
    // Issue #1191: a Component host inside a template whose slot content carries a retained
    // inner list. The retained registration happens when the inner node itself is walked
    // (after this group is recorded), so the flag is derived from the children below, once
    // their ordinals are known; see the group fix-up after the child loop.
    bool dynamic_children = false;
    for (const ir::Node& child : node.children) {
        DynamicChild entry;
        entry.kind = child.condition    ? DynamicChildKind::Conditional
                     : child.loop       ? DynamicChildKind::List
                     : child.slot_index ? DynamicChildKind::IndexedSlot
                                        : DynamicChildKind::Static;
        classify_instance_entry(module, child, entry);
        if (entry.kind != DynamicChildKind::Static) {
            entry.node = &child;
            dynamic_children = true;
        }
        entry.slot = child.kind == ir::NodeKind::Slot;
        entry.slot_name = entry.slot ? child.name : child.slot;
        entry.detached = child.kind == ir::NodeKind::Overlay;
        group.children.push_back(entry);
    }
    std::size_t group_index = plan.groups.size();
    if (dynamic_children) {
        plan.groups.push_back(std::move(group));
    }
    // Issue #1191: the retained registration for a List child happens during that child's own
    // walk (below), so the group flag is fixed up after the child loop, once ordinals and
    // registration are both known.
    if (node.loop || in_template) {
        if (painted_text(node) != nullptr && !collect_text_site(node, self)) {
            return false;
        }
    }
    // Recurse in IR order. A template root switches its subtree into template mode; the loop index
    // binding and the item budget are restored afterwards. A Component node opens a slot host for
    // its children (#1191): only a host that is itself the template root may carry a retained
    // inner list, and a nested host inside a retained inner list is one level too deep.
    // `my_list` names this node's own template slot in the plan (captured now, because a retained
    // inner list moves `current_list` for its subtree and this node's tail must still find it).
    const bool template_before = in_template;
    const unsigned template_ordinal_before = template_ordinal;
    const std::size_t list_before = current_list;
    const std::size_t my_list = node.loop ? current_list : list_before;
    if (node.loop && !slot_list_node) {
        in_template = true;
        template_ordinal = self;
    }
    bool pushed_host = false;
    if (node.kind == ir::NodeKind::Component) {
        slot_hosts.push_back(SlotHost{self, node.loop.has_value() && !slot_list_node, node.slot});
        pushed_host = true;
    }
    // An instance inside a template (or the template root instance itself) is owned per item.
    if (node.kind == ir::NodeKind::Component && in_template && !plan.lists.empty()) {
        plan.lists[current_list].instance_ordinals.push_back(self);
    }
    std::size_t group_child = 0;
    for (const ir::Node& child : node.children) {
        const unsigned before = ordinal;
        if (!walk(child, self, false)) {
            return false;
        }
        if (dynamic_children &&
            plan.groups[group_index].children[group_child].kind != DynamicChildKind::Static) {
            plan.groups[group_index].children[group_child].ordinal = before + 1;
            plan.groups[group_index].children[group_child].node = &child;
        }
        ++group_child;
    }
    // Issue #1191 fix-up: now that the children are walked, a List entry whose ordinal the
    // outer template records as retained flags this slot-host group (see the note above).
    if (dynamic_children && in_template && plan.groups[group_index].slot_host) {
        if (const ListTemplate* owner = plan.list(template_ordinal); owner != nullptr) {
            for (const DynamicChild& child : plan.groups[group_index].children) {
                if (child.kind == DynamicChildKind::List &&
                    std::find(owner->slot_lists.begin(), owner->slot_lists.end(), child.ordinal) !=
                        owner->slot_lists.end()) {
                    plan.groups[group_index].slot_list = true;
                    break;
                }
            }
        }
    }
    if (collection && node.item_template != nullptr) {
        // ir-v1 section 3.5: the item template is walked right after its collection node, so its
        // pre-order ordinals and its text sites line up with the generated item builder.
        in_template = true;
        template_ordinal = plan.lists[current_list].ordinal;
        if (!walk(*node.item_template, self, false, true)) {
            return false;
        }
        plan.lists[current_list].subtree_end = ordinal + 1;
        in_template = template_before;
        template_ordinal = template_ordinal_before;
        current_list = list_before;
    }
    if (suspense && node.fallback != nullptr) {
        // ADR-067 item 2: the fallback subtree is walked right after the content subtree, which is
        // the order emit_node emits them in, so every later ordinal stays aligned. The site is
        // addressed by the index captured at push time, not by reference: the recursive walk may
        // grow `plan.suspenses` (a nested boundary) and reallocate the vector.
        plan.suspenses[suspense_index].fallback_ordinal = ordinal + 1;
        if (!walk(*node.fallback, self, false)) {
            return false;
        }
        plan.suspenses[suspense_index].fallback_end = ordinal + 1;
    }
    if (node.loop) {
        plan.lists[my_list].subtree_end = ordinal + 1;
        in_template = template_before;
        template_ordinal = template_ordinal_before;
        current_list = list_before;
    }
    if (pushed_host) {
        slot_hosts.pop_back();
    }
    return true;
}

bool collect_dynamic_plan(const ir::Component& component, std::span<const ir::RecordType> records,
                          DynamicPlan& plan, std::string& error, const ir::IrModule* module) {
    PlanWalk walk{component, records, plan, error, 0, false, 0, 0, nullptr, {}};
    walk.module = module;
    if (!walk.walk(component.root, 0, true)) {
        return false;
    }
    // ADR-139: group consecutive presence-controlled conditional children of one parent so
    // mode="wait" and presenceMaxExiting can reason about the sibling set. A presence-controlled
    // keyed list gets its own group for the exiting-row cap. The children ordinals are known only
    // now, after the walk filled them in.
    unsigned next_group = 1;
    for (DynamicGroup& group : plan.groups) {
        PresenceGroup* current = nullptr;
        for (DynamicChild& child : group.children) {
            const bool controlled = child.kind == DynamicChildKind::Conditional &&
                                    child.node != nullptr && child.node->presence.has_value();
            if (!controlled) {
                current = nullptr;
                continue;
            }
            if (current == nullptr) {
                PresenceGroup entry;
                entry.id = next_group++;
                entry.parent_ordinal = group.parent_ordinal;
                entry.template_ordinal = group.template_ordinal;
                entry.wait = child.node->presence->wait;
                plan.presence_groups.push_back(std::move(entry));
                current = &plan.presence_groups.back();
            }
            child.presence_group = current->id;
            current->children.push_back(child.ordinal);
        }
    }
    for (ListTemplate& list : plan.lists) {
        if (!list.presence) {
            continue;
        }
        if (list.is_virtual) {
            return plan_detail::fail(error, "a VirtualList/VirtualGrid item template (`" +
                                                list.node->id +
                                                "`) cannot carry presence yet; use an eager list");
        }
        PresenceGroup entry;
        entry.id = next_group++;
        entry.parent_ordinal = list.parent_ordinal;
        entry.list_ordinal = list.ordinal;
        entry.wait = false;
        plan.presence_groups.push_back(std::move(entry));
        list.presence_group = plan.presence_groups.back().id;
    }
    plan.has_presence = !plan.presence_groups.empty();
    return true;
}

} // namespace tessera::compiler::codegen::internal
