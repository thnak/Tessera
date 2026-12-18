// SPDX-License-Identifier: MIT

// ADR-139: the generated presence tick for a presence-controlled keyed list. Live rows finish
// entering, per-item presence groups tick, and exiting rows finish, time out or leave through the
// presenceMaxExiting cap.

#include "emit_dynamic.hpp"
#include "emit_presence.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

void emit_destroy_exiting_row(CppWriter& writer, const ListTemplate& list,
                              const std::vector<ComponentInstance>& instances,
                              const std::string& row,
                              std::span<const CustomElementSite> custom_elements) {
    writer.open("if (" + row + ".item.root != nullptr)");
    writer.line("tessera::ui::Node* tessera_row_root = " + row + ".item.root;");
    writer.line("tessera::ui::presence_clear(*tessera_row_root);");
    emit_presence_item_cleanup(writer, list, instances, row + ".item", custom_elements);
    writer.open("if (tessera::ui::Node* tessera_row_parent = tessera_row_root->parent())");
    writer.line("std::unique_ptr<tessera::ui::Node> tessera_row_removed = "
                "tessera_row_parent->remove_child(*tessera_row_root);");
    writer.line(row + ".item.root = nullptr;");
    writer.close("");
    writer.line("else {");
    ++writer.indent;
    writer.line(row + ".item.root = nullptr;");
    writer.close("");
    writer.close("");
    writer.line(row + ".node.reset();");
}

std::string animating_expr(const std::string& node) {
    return "this->scheduler_ != nullptr && this->scheduler_->presence_animating(*" + node + ")";
}

} // namespace

void emit_presence_list_tick(CppWriter& writer, const DynamicPlan& plan, const ListTemplate& list,
                             const std::vector<ComponentInstance>& instances,
                             std::span<const CustomElementSite> custom_elements) {
    const std::string ordinal = std::to_string(list.ordinal);
    const std::string items = "list_" + ordinal + "_items_";
    const std::string exiting = "list_" + ordinal + "_exiting_";
    const std::string skip = "(this->scheduler_ != nullptr && this->scheduler_->skip_animations())";

    // Presence groups of conditionals inside this template, ticked per live row.
    std::vector<unsigned> item_parents;
    for (const DynamicGroup& group : plan.groups) {
        if (group.template_ordinal != list.ordinal) {
            continue;
        }
        for (const PresenceGroup& presence : plan.presence_groups) {
            if (presence.template_ordinal == list.ordinal && presence.list_ordinal == 0 &&
                presence.parent_ordinal == group.parent_ordinal) {
                item_parents.push_back(group.parent_ordinal);
                break;
            }
        }
    }

    writer.open("for (std::size_t tessera_item_i = 0; tessera_item_i < " + items +
                ".size(); ++tessera_item_i)");
    writer.line("auto& tessera_item = " + items + "[tessera_item_i];");
    writer.open("if (tessera_item.root != nullptr && tessera_item.presence.phase == "
                "tessera::ui::PresencePhase::Entering)");
    writer.line("if (style_synced) { tessera_item.presence.await_style = false; }");
    writer.open("if (!tessera_item.presence.await_style && (" + skip + " || !(" +
                animating_expr("tessera_item.root") + ")))");
    writer.line("tessera_item.presence.phase = tessera::ui::PresencePhase::Present;");
    writer.line("tessera::ui::presence_become_present(*tessera_item.root);");
    writer.line("tessera_changed = true;");
    writer.close("");
    writer.close("");
    for (const unsigned parent : item_parents) {
        writer.open("if (tick_item_presence_" + std::to_string(parent) +
                    "(tessera_item, dt, style_synced))");
        writer.line("tessera_changed = true;");
        writer.close("");
    }
    writer.close("");

    // The count cap drops the oldest exiting rows first.
    writer.open("while (" + exiting +
                ".size() > (this->scheduler_ != nullptr ? "
                "this->scheduler_->presence_limits().max_exiting : 32u))");
    writer.line("std::size_t tessera_oldest = 0;");
    writer.open("for (std::size_t tessera_i = 1; tessera_i < " + exiting +
                ".size(); "
                "++tessera_i)");
    writer.open("if (" + exiting + "[tessera_i].slot.exit_order < " + exiting +
                "[tessera_oldest].slot.exit_order)");
    writer.line("tessera_oldest = tessera_i;");
    writer.close("");
    writer.close("");
    writer.line("auto& tessera_row = " + exiting + "[tessera_oldest];");
    emit_destroy_exiting_row(writer, list, instances, "tessera_row", custom_elements);
    writer.line(exiting + ".erase(" + exiting +
                ".begin() + "
                "static_cast<std::ptrdiff_t>(tessera_oldest));");
    writer.line("tessera_changed = true;");
    writer.close("");

    // Progress each exiting row: completion, timeout and the timeout diagnostic.
    writer.open("for (std::size_t tessera_exiting_i = " + exiting +
                ".size(); tessera_exiting_i-- > 0;)");
    writer.line("auto& tessera_row = " + exiting + "[tessera_exiting_i];");
    writer.open("if (tessera_row.slot.phase != tessera::ui::PresencePhase::Exiting)");
    writer.line("continue;");
    writer.close("");
    writer.line("if (style_synced) { tessera_row.slot.await_style = false; }");
    writer.open("if (!tessera_row.slot.await_style && tessera_row.item.root != nullptr)");
    writer.line("const std::uint32_t tessera_timeout = this->scheduler_ != nullptr ? "
                "this->scheduler_->presence_limits().exit_timeout_ms : 1000u;");
    writer.line("if (!style_synced && tessera_timeout > 0u) { tessera_row.slot.exit_ms += dt * "
                "1000.0; }");
    writer.line("const bool tessera_animating = !(" + skip + ") && " +
                animating_expr("tessera_row.item.root") + ";");
    writer.open("if (!tessera_animating)");
    emit_destroy_exiting_row(writer, list, instances, "tessera_row", custom_elements);
    writer.line(exiting + ".erase(" + exiting +
                ".begin() + "
                "static_cast<std::ptrdiff_t>(tessera_exiting_i));");
    writer.line("tessera_changed = true;");
    writer.close("");
    writer.line("else if (tessera_timeout == 0u || tessera_row.slot.exit_ms >= "
                "static_cast<double>(tessera_timeout)) {");
    ++writer.indent;
    writer.open("if (tessera_timeout != 0u && this->scheduler_ != nullptr)");
    writer.line("this->scheduler_->report_diagnostic(\"TESSERA_PRESENCE_TIMEOUT\");");
    writer.close("");
    emit_destroy_exiting_row(writer, list, instances, "tessera_row", custom_elements);
    writer.line(exiting + ".erase(" + exiting +
                ".begin() + "
                "static_cast<std::ptrdiff_t>(tessera_exiting_i));");
    writer.line("tessera_changed = true;");
    --writer.indent;
    writer.line("}");
    writer.close("");
    writer.close("");
}

} // namespace tessera::compiler::codegen::internal
