// SPDX-License-Identifier: MIT

// Generated header pieces for the dynamic child forms: the bounded item cap, the per-list item node
// structs, the component members (branch slots, group parent pointers, item tables) and the method
// declarations (docs/design/compiler.md section 11).

#include "emit_dynamic.hpp"
#include "emit_flow_figure.hpp"
#include "emit_item_captures.hpp"
#include "emit_overlay.hpp"
#include "emit_props.hpp"
#include "emit_stage.hpp"
#include "emit_virtual.hpp"

#include <algorithm>
#include <string>

namespace tessera::compiler::codegen::internal {
namespace {

std::string ordinal_text(unsigned ordinal) {
    return std::to_string(ordinal);
}

} // namespace

bool source_needs_cache(const ir::Expr& source) {
    return source.kind != ir::ExprKind::Ref;
}

std::string derived_source_member(unsigned ordinal) {
    return "list_" + ordinal_text(ordinal) + "_src_";
}

std::string derived_source_set_member(unsigned ordinal) {
    return "list_" + ordinal_text(ordinal) + "_src_set_";
}

void emit_dynamic_item_structs(CppWriter& writer, const DynamicPlan& plan,
                               const std::vector<ComponentInstance>& instances,
                               const std::vector<EventAdapter>* adapters) {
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
    // Issue #1191: retained inner records come first, so an outer `Item_<n>` can hold its inner
    // table by value. An inner template keeps the ordinary item-record shape (texts, metadata,
    // branch slots, group parents, instances); only its ownership differs.
    for (const ListTemplate& list : plan.lists) {
        if (list.slot_lists.empty()) {
            continue;
        }
        for (const unsigned inner_ordinal : list.slot_lists) {
            const ListTemplate* inner = plan.list(inner_ordinal);
            if (inner == nullptr) {
                continue;
            }
            const std::string ordinal = ordinal_text(inner->ordinal);
            writer.line("// Retained inner list of `node::" + ordinal_text(list.ordinal) +
                        "` items: one generated row of one outer item's slot.");
            writer.line("struct Item_" + ordinal + " {");
            ++writer.indent;
            writer.line("tessera::ui::Node* root = nullptr;");
            writer.line("std::size_t id_slot = 0; // inner NodeId offset slot");
            writer.line("std::array<tessera::ui::Node*, " +
                        std::to_string(inner->text_sites.size()) + "> texts{};");
            if (!inner->metadata_sites.empty()) {
                const std::string count = std::to_string(inner->metadata_sites.size());
                writer.line("std::array<tessera::ui::Node*, " + count + "> meta_nodes{};");
                writer.line("std::array<std::string, " + count + "> meta_values{};");
            }
            if (adapters != nullptr) {
                emit_item_capture_members(writer, *inner, *adapters);
            }
            for (const DynamicGroup& group : plan.groups) {
                if (group.template_ordinal != inner->ordinal) {
                    continue;
                }
                for (const DynamicChild& child : group.children) {
                    if (child.kind != DynamicChildKind::Conditional) {
                        continue;
                    }
                    const std::string branch = ordinal_text(child.ordinal);
                    writer.line("std::unique_ptr<tessera::ui::Node> branch_" + branch + "_owned;");
                    writer.line("tessera::ui::Node* branch_" + branch + "_node = nullptr;");
                    writer.line("std::uint64_t branch_" + branch + "_hash = 0;");
                    writer.line("bool branch_" + branch + "_set = false;");
                    writer.line("bool branch_" + branch + "_present = false;");
                }
                writer.line("tessera::ui::Node* group_parent_" +
                            ordinal_text(group.parent_ordinal) + " = nullptr;");
            }
            for (const ComponentInstance& instance : instances) {
                if (instance.template_ordinal != inner->ordinal) {
                    continue;
                }
                writer.line("std::unique_ptr<" + instance.type_name + "> child_" +
                            ordinal_text(instance.ordinal) + ";");
                for (const PropBinding& binding : instance.props) {
                    if (prop_guard(binding.type) == PropGuard::Value ||
                        !binding.captures.empty()) {
                        writer.line("std::uint64_t " +
                                    prop_guard_member(instance.ordinal, binding.name) + " = 0;");
                    }
                }
            }
            --writer.indent;
            writer.line("};");
            writer.line("");
        }
    }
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
            }
            writer.line("// Dynamic child set of `node::" + ordinal_text(group.parent_ordinal) +
                        "` inside this item.");
            writer.line("tessera::ui::Node* group_parent_" + ordinal_text(group.parent_ordinal) +
                        " = nullptr;");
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
        if (list_parks_rows(list)) {
            const std::string item = "Item_" + ordinal_text(list.ordinal);
            writer.line(
                "// A row the list removed, kept for its key's return (issue #1450). The node is "
                "declared first so the item (and its instance) is destroyed before it.");
            writer.line("struct Parked_" + ordinal_text(list.ordinal) + " {");
            ++writer.indent;
            writer.line("std::unique_ptr<tessera::ui::Node> node;");
            writer.line(item + " item{};");
            writer.line("std::uint64_t hash = 0;");
            writer.line("bool set = false;");
            --writer.indent;
            writer.line("};");
        }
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
        writer.line("tessera::ui::UpdateScheduler* scheduler_ = nullptr;");
    }
}

void emit_dynamic_declarations(CppWriter& writer, const DynamicPlan& plan) {
    writer.line("// Generated dynamic child paths: deterministic child positions and bounded keyed "
                "lists.");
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

void emit_dynamic_helpers(CppWriter& writer, const DynamicPlan& plan) {
    if (plan.groups.empty() && plan.lists.empty()) {
        return;
    }
    writer.open("namespace");
    if (plan.has_lists) {
        // Item node ids: the template's pre-order ids offset by the item index, so one template
        // producing many instances keeps every generated NodeId unique (damage tracking and
        // automation key on it). One past the last pre-order id is the stride.
        writer.line("// Item nodes of a list template use `template id + item index * "
                    "kItemIdStride`.");
        writer.line("constexpr std::uint64_t kItemIdStride = " +
                    std::to_string(plan.max_ordinal + 1) + "ull;");
        bool has_slot_lists = false;
        for (const ListTemplate& list : plan.lists) {
            has_slot_lists = has_slot_lists || !list.slot_lists.empty();
        }
        if (has_slot_lists) {
            // Issue #1191: a retained inner row's id is `uiId + node_id_base_ + outer_slot *
            // kItemIdStride + inner_slot * kInnerItemIdStride`. Both strides are `max_ordinal + 1`
            // blocks, but slot counts are unbounded, so the inner multiplier is a wide odd
            // constant: `outer * stride + inner * wide` is injective in the pair for any slots
            // that fit a NodeId, where two equal small strides would alias (outer 1, inner 0) with
            // (outer 0, inner 1). The odd wide factor matches `kNodeIdBaseStride`'s rationale.
            writer.line("constexpr std::uint64_t kInnerItemIdStride = " +
                        std::to_string(plan.max_ordinal + 1) + "ull * 0x9E3779B97F4A7C15ull;");
        }
        writer.line("");
    }
    if (plan.has_conditionals || plan_has_windowed_lists(plan)) {
        // A conditional branch lives in its ownership slot while detached and in the parent while
        // attached; `live` is non-null only in the attached state, so a repeated update is a no-op.
        writer.line("// Attach (or reposition) a conditional branch at its deterministic child "
                    "position.");
        writer.line("void attach_child_at(tessera::ui::Node& parent, std::size_t index,");
        writer.line("                     std::unique_ptr<tessera::ui::Node>& slot,");
        writer.line("                     tessera::ui::Node*& live) {");
        ++writer.indent;
        writer.line("if (live == nullptr) {");
        ++writer.indent;
        writer.line("if (!slot) {");
        ++writer.indent;
        writer.line("return;");
        --writer.indent;
        writer.line("}");
        writer.line("const std::size_t at =");
        writer.line("    index < parent.children().size() ? index : parent.children().size();");
        writer.line("parent.insert_child(at, std::move(slot));");
        writer.line("live = parent.children()[at].get();");
        writer.line("return;");
        --writer.indent;
        writer.line("}");
        writer.line(
            "if (index < parent.children().size() && parent.children()[index].get() == live) {");
        ++writer.indent;
        writer.line("return;");
        --writer.indent;
        writer.line("}");
        writer.line("std::unique_ptr<tessera::ui::Node> moved = parent.remove_child(*live);");
        writer.line("parent.insert_child(index, std::move(moved));");
        --writer.indent;
        writer.line("}");
        writer.line("");
        writer.line(
            "// Detach a conditional branch, keeping its subtree alive for a later re-attach.");
        writer.line("void detach_child(tessera::ui::Node& parent,");
        writer.line("                  std::unique_ptr<tessera::ui::Node>& slot,");
        writer.line("                  tessera::ui::Node*& live) {");
        ++writer.indent;
        writer.line("if (live == nullptr) {");
        ++writer.indent;
        writer.line("return;");
        --writer.indent;
        writer.line("}");
        writer.line("slot = parent.remove_child(*live);");
        writer.line("live = nullptr;");
        --writer.indent;
        writer.line("}");
        writer.line("");
    }
    if (plan_has_windowed_lists(plan)) {
        emit_window_helper(writer);
    }
    writer.close("");
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal
