// SPDX-License-Identifier: MIT

// Generated file-local helpers of the dynamic child sets: the item-id stride constants and the
// attach/detach helpers of conditional branches (docs/design/compiler.md section 11). Split from
// emit_dynamic_header.cpp at the source-size budget.

#include "emit_dynamic_helpers.hpp"
#include "emit_window.hpp"
#include "plan/emit_dynamic_plan_query.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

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
