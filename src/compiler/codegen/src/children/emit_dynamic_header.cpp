// SPDX-License-Identifier: MIT

// Generated header pieces for the dynamic child forms: the bounded item cap, the per-list item node
// structs, the component members (branch slots, group parent pointers, item tables) and the method
// declarations (docs/design/compiler.md section 11).

#include "emit_dynamic_header.hpp"
#include "emit_window.hpp"
#include "nodes/emit_flow_figure.hpp"
#include "nodes/emit_item_captures.hpp"
#include "nodes/emit_overlay.hpp"
#include "nodes/emit_slot_list.hpp"
#include "nodes/emit_stage.hpp"
#include "plan/emit_dynamic_plan_query.hpp"
#include "plan/emit_virtual_geometry.hpp"
#include "props/emit_props.hpp"

#include <algorithm>
#include <memory>
#include <string>

namespace tessera::compiler::codegen::internal {
namespace {

std::string ordinal_text(unsigned ordinal) {
    return std::to_string(ordinal);
}

} // namespace

bool source_needs_cache(const ir::Expr& source) {
    // A constant list is already one static object; there is nothing to cache per instance.
    return source.kind != ir::ExprKind::Ref && source.kind != ir::ExprKind::Array;
}

std::string derived_source_member(unsigned ordinal) {
    return "list_" + ordinal_text(ordinal) + "_src_";
}

std::string derived_source_set_member(unsigned ordinal) {
    return "list_" + ordinal_text(ordinal) + "_src_set_";
}

void emit_dynamic_item_structs(CppWriter& writer, const DynamicPlan& plan,
                               const std::vector<ComponentInstance>& instances,
                               const std::vector<EventAdapter>* adapters,
                               std::span<const CustomElementSite> custom_elements) {
    if (plan.lists.empty()) {
        return;
    }
    // Issue #1199: the item-scoped scene-event adapter structs live beside the item structs (both
    // at namespace scope), so `Item_<n>` can own them. Emitted only for a capturing template.
    if (adapters != nullptr) {
        emit_item_capture_structs(writer, *adapters);
    }
    if (plan.has_virtual) {
        writer.line("// Initial capacity of a generated collection geometry (virtualization-v1.md");
        writer.line("// section 10). scroll_virtual_<n>() grows it up to the cap");
        writer.line("// below (issue #1244); a source past that cap is refused loudly.");
        writer.line("inline constexpr std::size_t kMaxGeneratedVirtualGeometryItems = 4096;");
        writer.line("inline constexpr std::size_t kMaxGeneratedVirtualGeometryGrowth = 1048576;");
        writer.line(
            "// `onEndReached` throttle (virtualization-v1.md section 10): a re-entry into");
        writer.line("// the end zone within this scroll distance of the last fire is suppressed.");
        writer.line("inline constexpr float kVirtualEndReachedThrottlePx = 200.0F;");
    }
    writer.line("");
    emit_retained_inner_item_structs(writer, plan, instances, adapters);
    for (const ListTemplate& list : plan.lists) {
        const bool retained_inner =
            std::any_of(plan.lists.begin(), plan.lists.end(), [&](const ListTemplate& outer) {
                return std::find(outer.slot_lists.begin(), outer.slot_lists.end(), list.ordinal) !=
                       outer.slot_lists.end();
            });
        if (retained_inner) {
            continue; // emitted above, before the outer record that holds its table
        }
        writer.line("// Generated nodes of one `node::" + ordinal_text(list.ordinal) + "` item (" +
                    std::to_string(list.text_sites.size()) +
                    " interpolated text node(s), template order).");
        writer.line("struct Item_" + ordinal_text(list.ordinal) + " {");
        ++writer.indent;
        writer.line("tessera::ui::Node* root = nullptr;");
        writer.line("std::size_t id_slot = 0; // NodeId offset slot; stable while the item lives");
        writer.line("std::array<tessera::ui::Node*, " + std::to_string(list.text_sites.size()) +
                    "> texts{};");
        if (!list.metadata_sites.empty()) {
            // Dynamic element metadata of one row (issue #1240): the node pointer the content pass
            // re-applies to and the current value the node borrows. The coarse item hash already
            // notices a change, and an unchanged value compares equal here. Emitted only for a
            // template that has one, so every other item struct keeps its exact bytes.
            const std::string count = std::to_string(list.metadata_sites.size());
            writer.line("// Dynamic per-item element metadata (className/id/role/aria-*/style).");
            writer.line("std::array<tessera::ui::Node*, " + count + "> meta_nodes{};");
            writer.line("std::array<std::string, " + count + "> meta_values{};");
        }
        emit_custom_element_item_members(writer, custom_elements, list);
        // Issue #1199: the item-scoped scene-event adapters this item's nodes bind. A
        // `unique_ptr` keeps the adapter's address stable across a keyed reconcile's `move` of the
        // record, so the node's installed context never goes stale.
        if (adapters != nullptr) {
            emit_item_capture_members(writer, list, *adapters);
        }
        for (const DynamicGroup& group : plan.groups) {
            if (group.template_ordinal != list.ordinal) {
                continue;
            }
            for (const DynamicChild& child : group.children) {
                if (child.kind != DynamicChildKind::Conditional) {
                    continue;
                }
                const std::string ordinal = ordinal_text(child.ordinal);
                writer.line("// `node::" + ordinal +
                            "` conditional branch of this item (attached at its source position).");
                writer.line("std::unique_ptr<tessera::ui::Node> branch_" + ordinal + "_owned;");
                writer.line("tessera::ui::Node* branch_" + ordinal + "_node = nullptr;");
                writer.line("std::uint64_t branch_" + ordinal + "_hash = 0;");
                writer.line("bool branch_" + ordinal + "_set = false;");
                writer.line("bool branch_" + ordinal + "_present = false;");
                if (child.node != nullptr && child.node->presence.has_value()) {
                    writer.line("tessera::ui::PresenceSlot branch_" + ordinal + "_presence;");
                }
            }
            writer.line("// Dynamic child set of `node::" + ordinal_text(group.parent_ordinal) +
                        "` inside this item.");
            writer.line("tessera::ui::Node* group_parent_" + ordinal_text(group.parent_ordinal) +
                        " = nullptr;");
        }
        bool item_presence = false;
        for (const PresenceGroup& group : plan.presence_groups) {
            if (group.template_ordinal == list.ordinal) {
                item_presence = true;
            }
        }
        if (item_presence) {
            writer.line("std::uint64_t presence_exit_seq = 0;");
        }
        if (list.presence) {
            writer.line("tessera::ui::PresenceSlot presence;");
        }
        // Issue #1191: one retained inner-list table per outer item. It lives and dies with this
        // record, exactly like the per-item instance whose slot it fills, so a removed outer key
        // drops its inner rows with it and a parked outer row keeps them.
        for (const unsigned inner_ordinal : list.slot_lists) {
            const std::string inner = ordinal_text(inner_ordinal);
            const std::string table = slot_list_table_prefix(inner_ordinal);
            writer.line("// Retained `node::" + inner +
                        "` list in this item's slot (one table per outer item, #1191).");
            writer.line("std::vector<Item_" + inner + "> " + table + "_items;");
            writer.line("std::vector<std::uint64_t> " + table + "_hashes;");
            writer.line("std::vector<bool> " + table + "_set;");
            writer.line("std::vector<std::string> " + table + "_keys;");
            writer.line("std::size_t " + table + "_count = 0;");
            writer.line("std::uint64_t " + table + "_order_hash = 0;");
            writer.line("bool " + table + "_order_set = false;");
        }
        for (const ComponentInstance& instance : instances) {
            if (instance.template_ordinal != list.ordinal) {
                continue;
            }
            writer.line("// Per-item `" + instance.component_id + "` instance (pre-order index " +
                        ordinal_text(instance.ordinal) + "); the item key owns its state.");
            writer.line("std::unique_ptr<" + instance.type_name + "> child_" +
                        ordinal_text(instance.ordinal) + ";");
            for (const PropBinding& binding : instance.props) {
                // A callback whose handler reads the loop names keeps the hash of the values its
                // lambda holds (issue #1196).
                if (prop_guard(binding.type) == PropGuard::Value || !binding.captures.empty()) {
                    writer.line("std::uint64_t " +
                                prop_guard_member(instance.ordinal, binding.name) + " = 0;");
                }
            }
        }
        --writer.indent;
        writer.line("};");
        if (list.presence) {
            writer.line("// ADR-139: one exiting row of `node::" + ordinal_text(list.ordinal) +
                        "` (kept attached/painted while its exit animation runs).");
            writer.line("struct Exiting_" + ordinal_text(list.ordinal) + " {");
            ++writer.indent;
            writer.line("tessera::ui::PresenceSlot slot;");
            writer.line("std::string key;");
            writer.line("std::uint64_t hash = 0;");
            writer.line("bool set = false;");
            writer.line("Item_" + ordinal_text(list.ordinal) + " item{};");
            writer.line(
                "std::unique_ptr<tessera::ui::Node> node; // null while attached to parent");
            --writer.indent;
            writer.line("};");
        }
        emit_custom_element_parked_struct(writer, list, custom_elements);
        writer.line("");
    }
}

void emit_dynamic_fields(CppWriter& writer, const DynamicPlan& plan) {
    emit_overlay_fields(writer, plan);     // ADR-081: the `<Overlay>` ownership slots
    emit_stage_fields(writer, plan);       // ADR-126: the `<Stage>` scenes
    emit_flow_figure_fields(writer, plan); // ADR-135: the `<FlowFigure>` compiled figures
    for (const DynamicGroup& group : plan.groups) {
        if (group.in_template()) {
            continue; // the item record owns a template's branch slots and group parents
        }
        for (const DynamicChild& child : group.children) {
            if (child.kind != DynamicChildKind::Conditional) {
                continue;
            }
            const std::string ordinal = ordinal_text(child.ordinal);
            writer.line("// `node::" + ordinal +
                        "` conditional branch (attached at its source "
                        "position while the condition holds).");
            writer.line("std::unique_ptr<tessera::ui::Node> branch_" + ordinal + "_owned_;");
            writer.line("tessera::ui::Node* branch_" + ordinal + "_node_ = nullptr;");
            writer.line("std::uint64_t branch_" + ordinal + "_hash_ = 0;");
            writer.line("bool branch_" + ordinal + "_set_ = false;");
            writer.line("bool branch_" + ordinal + "_present_ = false;");
            if (child.node != nullptr && child.node->presence.has_value()) {
                writer.line("tessera::ui::PresenceSlot branch_" + ordinal + "_presence_;");
            }
            if (child.lazy) {
                writer.line("// Built by build_branch_" + ordinal +
                            "() on the first show, not by build().");
                writer.line("bool branch_" + ordinal + "_built_ = false;");
            }
        }
        writer.line("// Dynamic child set of `node::" + ordinal_text(group.parent_ordinal) + "`.");
        writer.line("tessera::ui::Node* children_parent_" + ordinal_text(group.parent_ordinal) +
                    "_ = nullptr;");
    }
    for (const ListTemplate& list : plan.lists) {
        const std::string ordinal = ordinal_text(list.ordinal);
        if (list.is_virtual) {
            const std::string table = item_table_prefix(list);
            emit_virtual_geometry_fields(writer, list);
            writer.line(
                "// `node::" + ordinal_text(list.container_ordinal) +
                "` virtual item window (bounded; keyed reuse; the host applies the range).");
            writer.line("tessera::ui::Node* " + table + "_ = nullptr;");
            writer.line("std::vector<Item_" + ordinal + "> " + table + "_items_{};");
            writer.line("std::vector<std::uint64_t> " + table + "_hashes_{};");
            writer.line("std::vector<bool> " + table + "_set_{};");
            writer.line("std::vector<std::string> " + table + "_keys_{};");
            writer.line("std::size_t " + table + "_count_ = 0;");
            writer.line("std::size_t " + table + "_first_ = 0;");
            writer.line("std::uint64_t " + table + "_order_hash_ = 0;");
            writer.line("bool " + table + "_order_set_ = false;");
            writer.line(
                "// Geometry owned by the generated scroll handler; its count is synced from");
            writer.line("// the data source and update_virtual_geometry_<n>() re-seeds it on a");
            writer.line("// geometry change.");
            writer.line("tessera::ui::virtualization::ItemGeometry " + table + "_geometry_{{");
            writer.line("    kMaxGeneratedVirtualGeometryItems,");
            writer.line("    static_cast<float>(" + table + "_estimate_size_),");
            writer.line("    static_cast<float>(" + table + "_gap_)}};");
            writer.line("std::size_t " + table + "_geometry_count_ = 0;");
            writer.line("std::uint64_t " + table + "_geometry_hash_ = 0;");
            writer.line("bool " + table + "_geometry_set_ = false;");
            writer.line("std::uint64_t " + table + "_geometry_seeds_ = 0;");
            writer.line(
                "// The item at the viewport top and the ones after it, by key hash (section 6).");
            writer.line("std::size_t " + table + "_anchor_item_ = 0;");
            writer.line("std::array<std::uint64_t, 8> " + table + "_anchor_keys_{};");
            writer.line("std::size_t " + table + "_anchor_count_ = 0;");
            if (list.events.on_end_reached.present) {
                writer.line("// Edge/throttle state of the collection's `onEndReached`.");
                writer.line("bool " + table + "_end_armed_ = true;");
                writer.line("float " + table + "_end_fire_offset_ = 0.0f;");
                writer.line("std::uint64_t " + table + "_end_fires_ = 0;");
                writer.line("std::uint64_t " + table + "_end_throttled_ = 0;");
            }
            continue;
        }
        // Issue #1191: a retained inner list's table lives in the outer item record, so the
        // component declares no members for it.
        const bool retained_inner =
            std::any_of(plan.lists.begin(), plan.lists.end(), [&](const ListTemplate& outer) {
                return std::find(outer.slot_lists.begin(), outer.slot_lists.end(), list.ordinal) !=
                       outer.slot_lists.end();
            });
        if (retained_inner) {
            continue;
        }
        writer.line("// `node::" + ordinal + "` keyed list over `" + list.element_type +
                    "` items (bounded item table; reused by key).");
        writer.line("std::vector<Item_" + ordinal + "> list_" + ordinal + "_items_{};");
        writer.line("std::vector<std::uint64_t> list_" + ordinal + "_hashes_{};");
        writer.line("std::vector<bool> list_" + ordinal + "_set_{};");
        writer.line("std::vector<std::string> list_" + ordinal + "_keys_{};");
        writer.line("std::size_t list_" + ordinal + "_count_ = 0;");
        writer.line("std::uint64_t list_" + ordinal + "_order_hash_ = 0;");
        writer.line("bool list_" + ordinal + "_order_set_ = false;");
        if (list.presence) {
            writer.line("// ADR-139: exiting rows of this presence-controlled keyed list.");
            writer.line("std::vector<Exiting_" + ordinal + "> list_" + ordinal + "_exiting_{};");
        }
        if (list_parks_rows(list)) {
            writer.line("// Rows the filter removed, kept (unmounted) until their key returns.");
            writer.line("tessera::ui::ParkedRows<Parked_" + ordinal + "> list_" + ordinal +
                        "_parked_;");
        }
        if (list_is_windowed(list)) {
            emit_window_members(writer, list);
        }
        // A derived source is materialized into this member once per input change (issue #830):
        // `apply_state()` refreshes it under the loop's source mask and `apply_list_<n>()` reads
        // it.
        if (list.node != nullptr && list.node->loop.has_value() &&
            list.node->loop->source != nullptr && source_needs_cache(*list.node->loop->source)) {
            writer.line("// `node::" + ordinal +
                        "` cached derived source; recomputed only when an input cell is dirty.");
            writer.line("std::vector<" + list.element_cpp + "> " +
                        derived_source_member(list.ordinal) + "{};");
            writer.line("bool " + derived_source_set_member(list.ordinal) + " = false;");
        }
    }
    // Per-item component instances follow their owner: an item built after the owner was mounted
    // mounts immediately, and its update ticket joins the scheduler the owner was given.
    bool item_instances = false;
    for (const ListTemplate& list : plan.lists) {
        item_instances = item_instances || !list.instance_ordinals.empty();
    }
    if (item_instances || plan.has_lazy_branches()) {
        writer.line("// The owner's lifecycle and scheduler, so an item created later joins them.");
        writer.line("bool mounted_ = false;");
    }
    if (item_instances || plan.has_lazy_branches() || plan_has_presence(plan)) {
        writer.line("// The owner's scheduler, so late items and presence transitions join it.");
        writer.line("tessera::ui::UpdateScheduler* scheduler_ = nullptr;");
    }
    if (plan_has_presence(plan)) {
        writer.line("// ADR-139 monotonic exit order for the presenceMaxExiting cap.");
        writer.line("std::uint64_t presence_exit_seq_ = 0;");
    }
}

void emit_dynamic_declarations(CppWriter& writer, const DynamicPlan& plan) {
    writer.line("// Generated dynamic child paths: deterministic child positions and bounded keyed "
                "lists.");
    if (plan_has_presence(plan)) {
        writer.line("// ADR-139 presence state machine: one step per tick / post-style pass.");
        writer.line("bool tick_presence(double dt, bool style_synced);");
    }
    for (const DynamicGroup& group : plan.groups) {
        if (!group.in_template()) {
            writer.line("void apply_children_" + ordinal_text(group.parent_ordinal) + "();");
            for (const DynamicChild& child : group.children) {
                if (child.lazy) {
                    writer.line("void build_branch_" + ordinal_text(child.ordinal) + "();");
                }
            }
            continue;
        }
        const ListTemplate* owner = nullptr;
        for (const ListTemplate& list : plan.lists) {
            if (list.ordinal == group.template_ordinal) {
                owner = &list;
                break;
            }
        }
        if (owner == nullptr) {
            continue;
        }
        // A dynamic child set inside a list template runs per item, over the item record's own
        // branch slots (docs/design/compiler-node-state.md section 4).
        writer.line("void apply_item_children_" + ordinal_text(group.parent_ordinal) + "(Item_" +
                    ordinal_text(owner->ordinal) + "& tessera_out, const " + owner->element_cpp +
                    "& " + owner->item + ", std::size_t tessera_index);");
        if (plan_has_presence_children(plan, group.parent_ordinal)) {
            writer.line("bool tick_item_presence_" + ordinal_text(group.parent_ordinal) + "(Item_" +
                        ordinal_text(owner->ordinal) +
                        "& tessera_out, double dt, bool style_synced);");
        }
        if (group.slot_list) {
            // Issue #1191: the retained reconcile for this host's inner list, called from the
            // host's per-item walk at the List entry.
            const ListTemplate* inner =
                owner->slot_lists.empty() ? nullptr : plan.list(owner->slot_lists.front());
            if (inner != nullptr) {
                writer.line("void apply_slot_list_" + ordinal_text(inner->ordinal) + "(Item_" +
                            ordinal_text(owner->ordinal) +
                            "& tessera_out, tessera::ui::Node& parent, std::size_t position, "
                            "const " +
                            owner->element_cpp + "& " + owner->item +
                            ", std::size_t tessera_index);");
            }
        }
    }
    if (plan.has_idle_branches()) {
        writer.line("// UpdateTicket::idle hook (mount=\"idle\"): builds one waiting branch, true "
                    "if it did.");
        writer.line("bool idle_build();");
    }
    if (plan_has_windowed_lists(plan)) {
        writer.line(
            "// UpdateTicket::sync hook: measures the realized rows of every windowed list and");
        writer.line("// moves its window to the committed viewport; true while a window changed.");
        writer.line("bool sync_windowed_lists();");
        emit_window_method_declarations(writer, plan);
    }
    if (plan_has_virtual_lists(plan)) {
        writer.line(
            "// UpdateTicket::sync hook: realizes every virtual window from the laid-out scroll");
        writer.line("// offset and viewport (issue #1218); true while a window changed.");
        writer.line("bool sync_virtual_lists();");
        writer.line("bool virtual_sync_stale_ = true;");
        for (const ListTemplate& list : plan.lists) {
            if (list.is_virtual) {
                const std::string base = "virtual_" + ordinal_text(list.container_ordinal) + "_";
                writer.line("float " + base + "sync_scroll_ = -1.0f;");
                writer.line("float " + base + "sync_viewport_ = -1.0f;");
                writer.line("float " + base + "lead_ = 0.0f;");
                writer.line("tessera::ui::virtualization::InlinePx " + base + "gap_px_;");
            }
        }
    }
    for (const ListTemplate& list : plan.lists) {
        const std::string ordinal = ordinal_text(list.ordinal);
        // Issue #1191: a retained inner list builds its rows through the outer builder's item
        // mode, so it has no member builder of its own; its content pass runs inside the outer
        // item's pass.
        const bool retained_inner =
            std::any_of(plan.lists.begin(), plan.lists.end(), [&](const ListTemplate& outer) {
                return std::find(outer.slot_lists.begin(), outer.slot_lists.end(), list.ordinal) !=
                       outer.slot_lists.end();
            });
        if (retained_inner) {
            continue;
        }
        writer.line("std::unique_ptr<tessera::ui::Node> build_item_" + ordinal + "(const " +
                    list.element_cpp + "& " + list.item +
                    ", std::size_t tessera_index, std::size_t tessera_id_slot, Item_" + ordinal +
                    "& tessera_out);");
        writer.line("void apply_item_" + ordinal + "(std::size_t tessera_slot, const " +
                    list.element_cpp + "& " + list.item + ", std::size_t tessera_index);");
        if (list.is_virtual) {
            writer.line("// Applies the half-open realized window the host computed with");
            writer.line("// tessera::ui::virtualization::ItemGeometry; the table is reused by "
                        "key.");
            writer.line("void apply_virtual_" + ordinal_text(list.container_ordinal) +
                        "(std::size_t tessera_first, std::size_t tessera_last);");
            writer.line("// Re-seeds the geometry from the current geometry props/state and");
            writer.line("// re-anchors the offset so the item at the viewport start keeps its");
            writer.line("// place; true only when an input changed (hash-guarded).");
            writer.line("bool update_virtual_geometry_" + ordinal_text(list.container_ordinal) +
                        "(float& tessera_scroll, float tessera_viewport);");
            writer.line("// Applies one scroll offset: refines the geometry from realized item");
            writer.line("// measures (updating the offset in place on a re-anchor), applies the");
            writer.line("// window, then dispatches the collection events. False when the data");
            writer.line("// source exceeds the generated geometry cap.");
            writer.line("bool scroll_virtual_" + ordinal_text(list.container_ordinal) +
                        "(float& tessera_scroll, float tessera_viewport);");
            continue;
        }
        writer.line("void apply_list_" + ordinal +
                    "(tessera::ui::Node& parent, std::size_t insert_at);");
    }
    emit_stage_declarations(writer, plan);
    emit_flow_figure_declarations(writer, plan);
}

bool emit_dynamic_item_structs_with_captures(CppWriter& writer, const ir::Component& component,
                                             const std::vector<const ir::Binding*>& bindings,
                                             const std::vector<ControlledInput>& controlled_inputs,
                                             const DynamicPlan& plan,
                                             const std::vector<ComponentInstance>& instances,
                                             HandlerCaptureTable& capture_table, std::string& error,
                                             std::span<const ir::RecordType> records,
                                             std::span<const CustomElementSite> custom_elements) {
    std::vector<EventAdapter> adapters;
    unsigned ordinal = 0;
    if (!collect_event_adapters(component.root, component, bindings, controlled_inputs, ordinal,
                                adapters, error, &plan, false, records)) {
        return false;
    }
    bool has_captures = false;
    for (const EventAdapter& adapter : adapters) {
        has_captures = has_captures || adapter.item_capture;
    }
    emit_dynamic_item_structs(writer, plan, instances, has_captures ? &adapters : nullptr,
                              custom_elements);
    return collect_handler_captures(component, plan, capture_table, error, records);
}

} // namespace tessera::compiler::codegen::internal
