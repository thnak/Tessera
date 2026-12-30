// SPDX-License-Identifier: MIT

// Text interpolation collection and the generated apply_state()/update() path
// (docs/design/compiler.md section 11). The value typing, formatting helpers and hash/append
// emission live in value_ops.cpp and are shared with the keyed-list item content pass.

#include "core/emit_common.hpp"
#include "emit_dynamic_header.hpp"
#include "expr/emit_expr.hpp"
#include "forms/emit_forms.hpp"
#include "interpolation.hpp"
#include "nodes/emit_markdown.hpp"
#include "nodes/emit_media.hpp"
#include "nodes/emit_overlay.hpp"
#include "nodes/emit_stage.hpp"
#include "plan/emit_metadata.hpp"
#include "plan/emit_static_names.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

} // namespace

bool emit_apply_state(CppWriter& writer, const ir::Component& component,
                      std::span<const ir::RecordType> records,
                      const std::vector<DynamicText>& text_entries,
                      const std::vector<DynamicMetadata>& metadata_entries,
                      const std::vector<ControlledInput>& controlled_inputs,
                      const DynamicPlan& plan, const FormPlan& forms, bool has_props,
                      bool has_custom_elements, std::string& error,
                      std::span<const ComponentInstance> instances) {
    writer.open("void " + component.name + "::apply_state()");
    // The bits this pass consumes. A setter that fires during the pass raises a bit that is not in
    // the snapshot, so it survives for the next pass (ADR-056 decision 2).
    writer.line("const auto consumed_dirty = dirty_;");
    // Props flow caller -> callee before anything the callee renders is refreshed: the host calls
    // this component's update(), which runs apply_state() and then the child updates.
    if (has_props) {
        writer.line("apply_props();");
    }
    // ADR-133: a multi-root instance's roots are part of this tree, so the props just written
    // repaint them in this pass, not at a later scheduler flush (apply_state is dirty-gated).
    for (const ComponentInstance& instance : instances) {
        if (instance.hostless && !instance.in_template()) {
            writer.line("this->" + instance_member(instance.ordinal) + ".apply_state();");
        }
    }
    // The controller is seeded during build(); its values/errors are re-read after the props.
    emit_form_state_calls(writer, forms);
    // A derived list source (`listFilter`/`listSlice`) is a cached member (issue #830): recompute
    // it here, before the child walks that read it, and only when one of its input cells is dirty.
    // The `ListSource` mask is the source expression's own reads alone, a strictly smaller set than
    // the `ListItem` mask (which also carries the template's content). A `Ref` source has no cache
    // and emits nothing here.
    for (const ListTemplate& list : plan.lists) {
        if (list.is_virtual || list.outer_ordinal != 0 || list.node == nullptr ||
            !list.node->loop.has_value() || list.node->loop->source == nullptr ||
            !source_needs_cache(*list.node->loop->source)) {
            continue;
        }
        if (open_dirty_gate(writer, plan.dirty, BindingKind::ListSource, list.ordinal, {},
                            "source:" + std::to_string(list.ordinal))) {
            const ExprEmission source = emit_expr(*list.node->loop->source, component);
            if (!source.error.empty()) {
                return fail(error, "the source of `" + list.node->id + "`: " + source.error);
            }
            writer.line(derived_source_member(list.ordinal) + " = " + source.text + ";");
            writer.line(derived_source_set_member(list.ordinal) + " = true;");
            close_dirty_gate(writer, true);
        }
    }
    // The child set first: a newly attached branch or list item owns nodes whose text the
    // interpolation below may then refresh in the same pass. A dynamic set inside a list template
    // is per item and runs in the item content pass instead (docs/design/compiler-node-state.md 4).
    for (const DynamicGroup& group : plan.groups) {
        if (group.in_template()) {
            continue;
        }
        writer.line("apply_children_" + std::to_string(group.parent_ordinal) + "();");
    }
    for (const DynamicText& entry : text_entries) {
        const std::string suffix = std::to_string(entry.ordinal);
        const std::string hash = "hash_" + suffix;
        const bool gated = open_dirty_gate(writer, plan.dirty, BindingKind::Text, entry.ordinal, {},
                                           "text:" + suffix);
        writer.line("std::uint64_t " + hash + " = tessera::ui::kEffectHashSeed;");
        if (!emit_value_ops(writer, *entry.text, component, records, {}, hash, "", error)) {
            return false;
        }
        writer.open("if (!text_node_" + suffix + "_set_ || " + hash + " != text_node_" + suffix +
                    "_hash_)");
        ++writer.indent;
        writer.line("text_node_" + suffix + "_hash_ = " + hash + ";");
        writer.line("text_node_" + suffix + "_set_ = true;");
        writer.line("std::string next_" + suffix + ";");
        if (!emit_value_ops(writer, *entry.text, component, records, {}, "", "next_" + suffix,
                            error)) {
            return false;
        }
        writer.line("text_node_" + suffix + "_value_ = std::move(next_" + suffix + ");");
        writer.line("tessera::ui::PaintData paint_" + suffix + ";");
        writer.line("paint_" + suffix + ".text = text_node_" + suffix + "_value_;");
        if (entry.wrap_mode >= 0) {
            // A TextArea's `wrap` (issue #1252) must survive every rebuild, not just the seed.
            writer.line("paint_" + suffix + ".wrap = tessera::ui::PaintWrap::" +
                        std::string(entry.wrap_mode == 0 ? "NoWrap" : "Wrap") + ";");
        }
        writer.line("text_node_" + suffix + "_->set_paint_data(std::move(paint_" + suffix + "));");
        --writer.indent;
        writer.close("");
        close_dirty_gate(writer, gated);
    }
    for (const DynamicMetadata& entry : metadata_entries) {
        const std::string base = metadata_member(entry);
        const std::string hash = base + "_hash";
        const bool is_style = entry.field == MetadataField::Style;
        const bool gated = open_dirty_gate(
            writer, plan.dirty, is_style ? BindingKind::Style : BindingKind::Metadata,
            entry.ordinal, entry.name,
            (is_style ? "style:" : "meta:") + std::to_string(entry.ordinal) + ":" + entry.name);
        writer.line("std::uint64_t " + hash + " = tessera::ui::kEffectHashSeed;");
        if (!emit_value_ops(writer, *entry.value, component, records, {}, hash, "", error)) {
            return false;
        }
        writer.open("if (!" + base + "_set_ || " + hash + " != " + base + "_hash_)");
        ++writer.indent;
        writer.line(base + "_hash_ = " + hash + ";");
        writer.line(base + "_set_ = true;");
        // ADR-120: a class whose every value is known is a choice among build-time handles, with no
        // string built and nothing interned when it flips.
        if (entry.field == MetadataField::ClassName) {
            std::string choice_error;
            if (const auto choice = closed_class_choice(*entry.value, component, choice_error)) {
                writer.line(base + "_node_->set_class_name(" + *choice + ");");
                --writer.indent;
                writer.close("");
                close_dirty_gate(writer, gated);
                continue;
            }
            if (!choice_error.empty()) {
                return fail(error, choice_error);
            }
        }
        writer.line("std::string next_" + base + ";");
        if (!emit_value_ops(writer, *entry.value, component, records, {}, "", "next_" + base,
                            error)) {
            return false;
        }
        writer.line("if (" + base + "_value_ != next_" + base + ") {");
        ++writer.indent;
        // Move the old buffer out before overwriting: the node borrows a view into `_value_`, so
        // assigning in place would mutate the view before the setter can compare it.
        writer.line("std::string previous_" + base + " = std::move(" + base + "_value_);");
        writer.line(base + "_value_ = std::move(next_" + base + ");");
        if (entry.field == MetadataField::MarkdownSource) {
            const std::string member = markdown_member(entry.ordinal);
            writer.open("if (this->" + member + ")");
            writer.line("this->" + member + "->set_source(" + base + "_value_);");
            writer.close("");
        } else {
            emit_metadata_apply(writer, entry.field, entry.name, base + "_node_", base + "_value_");
        }
        --writer.indent;
        writer.close("");
        --writer.indent;
        writer.line("}");
        close_dirty_gate(writer, gated);
    }
    // The editor sync stays ungated: a controlled field whose handler left the state unchanged
    // must still snap back to it.
    emit_controlled_apply(writer, controlled_inputs);
    // ADR-081: the overlays' `open` props go to their bindings after every node they hold is
    // refreshed, so a content that opens in this pass is already current.
    if (!emit_overlay_update(writer, component, plan, error)) {
        return false;
    }
    // ADR-126: each Stage is rebuilt from the current state when its element tree changed.
    emit_stage_update(writer, plan);
    emit_media_update(writer, collect_media_sites(component.root));
    // Issue #1432: forward the current prop expressions to every mounted CustomElement after the
    // state/metadata pass refreshed; pre-mount this is a no-op (`element_host_` is null).
    if (has_custom_elements) {
        writer.line("sync_elements();");
    }
    writer.line("dirty_.clear(consumed_dirty);");
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal