// SPDX-License-Identifier: MIT

// The per-item content pass `apply_item_<n>(slot, item, index)` (docs/design/compiler.md section
// 11), split out of emit_list.cpp when that file reached its line budget. It hash-compares the
// item's interpolated values and re-applies only a changed one: the interpolated text through
// PaintData, and the per-item element metadata (className/id/role/aria-*/inline style, issue #1240)
// through the node setters. Everything it re-reads lives in the keyed item record, so an unchanged
// item allocates nothing and touches no node.

#include "emit_item_content.hpp"
#include "interpolation.hpp"
#include "nodes/emit_item_captures.hpp"
#include "plan/emit_dynamic_plan_query.hpp"
#include "plan/emit_metadata.hpp"
#include "plan/emit_nested.hpp"
#include "props/emit_props.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

bool emit_apply_item(CppWriter& writer, const ir::Component& component,
                     std::span<const ir::RecordType> records, const DynamicPlan& plan,
                     const ListTemplate& list, const std::vector<ComponentInstance>& instances,
                     const std::vector<EventAdapter>& adapters,
                     std::span<const CustomElementSite> custom_elements, std::string& error) {
    const std::string ordinal = std::to_string(list.ordinal);
    const std::string table = item_table_prefix(list);
    writer.open("void " + component.name + "::apply_item_" + ordinal +
                "(std::size_t tessera_slot, const " + list.element_cpp + "& " + list.item +
                ", std::size_t tessera_index" + outer_params(list) + ")");
    writer.line("(void)" + list.item + ";");
    writer.line("(void)tessera_index;");
    emit_inner_preamble(writer, list);
    const LocalBindings locals = list_locals(list, "static_cast<int>(tessera_index)");
    // Issue #1199: refresh the item-scoped scene-event adapter values from this item's current
    // loop values before anything else, so a click after a reorder sees the row's new item.
    if (!emit_item_capture_apply(writer, list, table + "_items_[tessera_slot]", adapters, locals,
                                 error)) {
        return false;
    }
    // Issue #1432: refresh this row's custom-element prop bags and handler capture values from
    // the item's current loop values; sync_elements() forwards them to the hosted instances.
    if (!emit_custom_element_item_apply(writer, component, custom_elements, list,
                                        table + "_items_[tessera_slot]", locals, records, error)) {
        return false;
    }
    // Per-item child sets next: a branch attaches/detaches inside the item, at its source position.
    // A walk that holds an inner list reconciles it at the List entry.
    for (const DynamicGroup& group : plan.groups) {
        if (group.template_ordinal != list.ordinal) {
            continue;
        }
        writer.line("apply_item_children_" + std::to_string(group.parent_ordinal) + "(" + table +
                    "_items_[tessera_slot], " + list.item + ", tessera_index" + outer_args(list) +
                    ");");
    }
    // Per-item props of this item's component instances: hash-guarded, so an unchanged item copies
    // nothing (docs/design/compiler-node-state.md section 3).
    for (const ComponentInstance& instance : instances) {
        if (instance.template_ordinal != list.ordinal) {
            continue;
        }
        const std::string field =
            table + "_items_[tessera_slot].child_" + std::to_string(instance.ordinal);
        writer.line("// `" + instance.component_id + "` instance props of this item.");
        if (!emit_item_instance_props(writer, component, instance, table + "_items_[tessera_slot]",
                                      field, locals, false, error, records)) {
            return false;
        }
    }
    writer.line("std::uint64_t tessera_hash = tessera::ui::kEffectHashSeed;");
    for (const ListTextSite& site : list.text_sites) {
        if (!emit_value_ops(writer, *site.text, component, records, locals, "tessera_hash", "",
                            error)) {
            return false;
        }
    }
    for (const ListMetadataSite& site : list.metadata_sites) {
        if (!emit_value_ops(writer, *site.value, component, records, locals, "tessera_hash", "",
                            error)) {
            return false;
        }
    }
    writer.open("if (!" + table + "_set_[tessera_slot] || tessera_hash != " + table +
                "_hashes_[tessera_slot])");
    writer.line(table + "_set_[tessera_slot] = true;");
    writer.line(table + "_hashes_[tessera_slot] = tessera_hash;");
    // Item record of this row: the interpolated text and metadata values are re-read from it.
    const std::string record = table + "_items_[tessera_slot]";
    for (const ListTextSite& site : list.text_sites) {
        const std::string site_text = std::to_string(site.site);
        writer.line("std::string tessera_text_" + site_text + ";");
        if (!emit_value_ops(writer, *site.text, component, records, locals, "",
                            "tessera_text_" + site_text, error)) {
            return false;
        }
        writer.line("tessera::ui::PaintData tessera_paint_" + site_text + ";");
        writer.line("tessera_paint_" + site_text + ".text = std::move(tessera_text_" + site_text +
                    ");");
        if (site.wrap_mode >= 0) {
            writer.line("tessera_paint_" + site_text + ".wrap = tessera::ui::PaintWrap::" +
                        std::string(site.wrap_mode == 0 ? "NoWrap" : "Wrap") + ";");
        }
        writer.line(record + ".texts[" + site_text + "]->set_paint_data(std::move(tessera_paint_" +
                    site_text + "));");
    }
    // Per-item element metadata (issue #1240): the coarse item hash above includes every metadata
    // value, so a change re-runs this pass; a value that did not actually change compares equal to
    // the item record's owned string and leaves the node untouched. Mirrors the item text path.
    for (const ListMetadataSite& site : list.metadata_sites) {
        const std::string site_text = std::to_string(site.site);
        const std::string node = record + ".meta_nodes[" + site_text + "]";
        const std::string value = record + ".meta_values[" + site_text + "]";
        writer.line("std::string tessera_meta_next_" + site_text + ";");
        if (!emit_value_ops(writer, *site.value, component, records, locals, "",
                            "tessera_meta_next_" + site_text, error)) {
            return false;
        }
        writer.open("if (" + value + " != tessera_meta_next_" + site_text + ")");
        // Move the old buffer out before overwriting: the node borrows a view into `value`, so
        // assigning in place would mutate the view before the setter can compare it.
        writer.line("std::string tessera_meta_previous_" + site_text + " = std::move(" + value +
                    ");");
        writer.line(value + " = std::move(tessera_meta_next_" + site_text + ");");
        emit_metadata_apply(writer, site.field, site.name, node, value);
        writer.close("");
    }
    writer.close("");
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
