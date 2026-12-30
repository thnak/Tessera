// SPDX-License-Identifier: MIT

// Collection and validation of the dynamic child forms: conditional branches and keyed list
// templates (docs/design/compiler.md section 11). The walk uses the same pre-order ordinal
// numbering as emit_node, counting template subtrees so ids, dynamic-text order and item ids agree.

#include "core/painted_text.hpp"
#include "emit_dynamic_plan_walk.hpp"
#include "emit_multi_root.hpp"
#include "expr/emit_expr.hpp"
#include "expr/value_ops.hpp"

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
    const std::size_t entry_list = current_list;
    plan.max_ordinal = self;
    switch (node.kind) {
    case ir::NodeKind::VirtualList:
    case ir::NodeKind::VirtualGrid:
        if (in_template) {
            return fail(error, "a virtual collection (`" + node.id +
                                   "`) inside a list template is not supported; a virtual "
                                   "collection scrolls on its own, so use an eager `.map` here");
        }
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
    // A `.map` inside a list template is an inner list: the outer item's record owns its table.
    const bool inner_list = node.loop.has_value() && in_template && !is_virtual_template_root;
    if (inner_list) {
        if (!collect_inner_list(node, self, parent_ordinal)) {
            return false;
        }
    } else if (node.loop && !is_virtual_template_root &&
               !collect_template(node, self, parent_ordinal)) {
        return false;
    }
    if (node.condition && node.presence && !plan.lists.empty() && in_template &&
        plan.lists[current_list].outer_ordinal != 0) {
        return fail(error, "`" + node.id +
                               "` carries presence inside a list that is inside another list; "
                               "enter and exit animations are not supported at the second level");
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
            locals = template_locals();
        }
        const ExprEmission condition = emit_expr(*node.condition, component, locals, records);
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
    if (node.loop || in_template) {
        if (painted_text(node) != nullptr && !collect_text_site(node, self)) {
            return false;
        }
    }
    // Recurse in IR order. A template root switches its subtree into template mode; the loop index
    // binding and the item budget are restored afterwards. `my_list` names this node's own
    // template slot in the plan (the walk of an inner list moves `current_list`).
    const bool template_before = in_template;
    const unsigned template_ordinal_before = template_ordinal;
    const std::size_t my_list = current_list;
    if (node.loop) {
        in_template = true;
        template_ordinal = self;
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
        current_list = entry_list;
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
        current_list = entry_list;
    }
    return true;
}

namespace {

// The outer template's side of each inner-list link, filled once every ordinal is known.
void link_inner_lists(DynamicPlan& plan) {
    for (const ListTemplate& inner : plan.lists) {
        if (inner.outer_ordinal == 0) {
            continue;
        }
        for (ListTemplate& outer : plan.lists) {
            if (outer.ordinal == inner.outer_ordinal) {
                outer.inner_lists.push_back({inner.ordinal, inner.instance_ordinals});
            }
        }
    }
}

} // namespace

bool collect_dynamic_plan(const ir::Component& component, std::span<const ir::RecordType> records,
                          DynamicPlan& plan, std::string& error, const ir::IrModule* module) {
    PlanWalk walk{component, records, plan, error, 0, false, 0, 0, nullptr};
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
    link_inner_lists(plan);
    return true;
}

} // namespace tessera::compiler::codegen::internal
