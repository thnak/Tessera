// SPDX-License-Identifier: MIT

// ADR-139: the keyed-list half of `AnimatePresence`. A presence-controlled list keeps removed rows
// in `list_<n>_exiting_`, attached and painted until their exit animation ends (or a cap removes
// them), and reverses a removed key back into its row while it is still exiting.

#include "emit_dynamic_header.hpp"
#include "expr/emit_expr.hpp"
#include "expr/value_ops.hpp"
#include "hooks/emit_item_instances.hpp"
#include "plan/emit_dynamic_plan_query.hpp"
#include "plan/emit_nested.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

} // namespace

namespace {

void freeze_record(CppWriter& writer, const std::vector<unsigned>& ordinals,
                   const std::vector<ComponentInstance>& instances, const std::string& item) {
    for (const unsigned instance_ordinal : ordinals) {
        const std::string field = item + ".child_" + std::to_string(instance_ordinal);
        writer.open("if (" + field + " != nullptr)");
        if (instance_has_behaviors(instances, instance_ordinal)) {
            writer.line("if (behavior_router_ != nullptr) { " + field + "->detach_behaviors(); }");
        }
        writer.line("if (scheduler_ != nullptr) { " + field + "->detach_scheduler(*scheduler_); }");
        writer.close("");
    }
}

void unfreeze_record(CppWriter& writer, const std::vector<unsigned>& ordinals,
                     const std::vector<ComponentInstance>& instances, const std::string& item) {
    for (const unsigned instance_ordinal : ordinals) {
        const std::string field = item + ".child_" + std::to_string(instance_ordinal);
        writer.open("if (" + field + " != nullptr)");
        writer.line("if (scheduler_ != nullptr) { " + field + "->attach_scheduler(*scheduler_); }");
        if (instance_has_behaviors(instances, instance_ordinal)) {
            writer.line("if (behavior_router_ != nullptr) { " + field +
                        "->attach_behaviors(*behavior_router_); }");
        }
        writer.close("");
    }
}

void cleanup_record(CppWriter& writer, const std::vector<unsigned>& ordinals,
                    const std::vector<ComponentInstance>& instances, const std::string& item) {
    for (const unsigned instance_ordinal : ordinals) {
        const std::string field = item + ".child_" + std::to_string(instance_ordinal);
        writer.open("if (" + field + " != nullptr)");
        if (instance_has_behaviors(instances, instance_ordinal)) {
            writer.line("if (behavior_router_ != nullptr) { " + field + "->detach_behaviors(); }");
        }
        writer.line("if (mounted_) { " + field + "->unmount(); }");
        writer.line("if (scheduler_ != nullptr) { " + field + "->detach_scheduler(*scheduler_); }");
        writer.close("");
    }
}

} // namespace

void emit_presence_item_freeze(CppWriter& writer, const ListTemplate& list,
                               const std::vector<ComponentInstance>& instances,
                               const std::string& item) {
    freeze_record(writer, list.instance_ordinals, instances, item);
    for_each_inner_instance_row(writer, list, item,
                                [&](const std::string& row, const std::vector<unsigned>& ordinals) {
                                    freeze_record(writer, ordinals, instances, row);
                                });
}

void emit_presence_item_unfreeze(CppWriter& writer, const ListTemplate& list,
                                 const std::vector<ComponentInstance>& instances,
                                 const std::string& item) {
    unfreeze_record(writer, list.instance_ordinals, instances, item);
    for_each_inner_instance_row(writer, list, item,
                                [&](const std::string& row, const std::vector<unsigned>& ordinals) {
                                    unfreeze_record(writer, ordinals, instances, row);
                                });
}

void emit_presence_item_cleanup(CppWriter& writer, const ListTemplate& list,
                                const std::vector<ComponentInstance>& instances,
                                const std::string& item,
                                std::span<const CustomElementSite> custom_elements) {
    if (list_has_custom_elements(custom_elements, list)) {
        emit_custom_element_item_detach(writer, custom_elements, list, item);
    }
    cleanup_record(writer, list.instance_ordinals, instances, item);
    for_each_inner_instance_row(writer, list, item,
                                [&](const std::string& row, const std::vector<unsigned>& ordinals) {
                                    cleanup_record(writer, ordinals, instances, row);
                                });
}

bool emit_presence_list_apply(CppWriter& writer, const ir::Component& component,
                              std::span<const ir::RecordType> records, const DynamicPlan& plan,
                              const ListTemplate& list,
                              const std::vector<ComponentInstance>& instances,
                              std::span<const CustomElementSite> custom_elements,
                              std::string& error) {
    (void)plan;
    const std::string ordinal = std::to_string(list.ordinal);
    const std::string item_type = "Item_" + ordinal;
    const std::string exiting_type = "Exiting_" + ordinal;
    const std::string items = "list_" + ordinal + "_items_";
    const std::string hashes = "list_" + ordinal + "_hashes_";
    const std::string sets = "list_" + ordinal + "_set_";
    const std::string keys = "list_" + ordinal + "_keys_";
    const std::string exiting = "list_" + ordinal + "_exiting_";
    const std::string count = "list_" + ordinal + "_count_";
    const std::string order_hash = "list_" + ordinal + "_order_hash_";
    const std::string order_set = "list_" + ordinal + "_order_set_";

    writer.open("void " + component.name + "::apply_list_" + ordinal +
                "(tessera::ui::Node& parent, std::size_t insert_at)");
    const ir::Expr& source_expr = *list.node->loop->source;
    const ExprEmission emission = emit_expr(source_expr, component);
    if (!emission.error.empty()) {
        return fail(error, "the source of `" + list.node->id + "`: " + emission.error);
    }
    const std::string source =
        source_needs_cache(source_expr) ? derived_source_member(list.ordinal) : emission.text;
    const LocalBindings key_locals = list_locals(list, "static_cast<int>(tessera_position)");
    const LocalBindings next_locals = list_locals(list, "static_cast<int>(tessera_next)");
    writer.line("const bool tessera_presence_first = !" + order_set + ";");
    writer.line("std::uint64_t tessera_order = tessera::ui::kEffectHashSeed;");
    writer.line("std::size_t tessera_position = 0;");
    writer.open("for (const " + list.element_cpp + "& " + list.item + " : " + source + ")");
    writer.line("(void)" + list.item + ";");
    if (!emit_value_ops(writer, *list.node->key, component, records, key_locals, "tessera_order",
                        "", error)) {
        return false;
    }
    writer.line("++tessera_position;");
    writer.close("");
    writer.line("tessera_order = tessera::ui::effect_hash(tessera_order, "
                "static_cast<int>(tessera_position));");
    writer.open("if (!" + order_set + " || tessera_order != " + order_hash + ")");
    writer.line(order_set + " = true;");
    writer.line(order_hash + " = tessera_order;");
    writer.open("for (auto& tessera_row : " + exiting + ")");
    writer.open("if (tessera_row.item.root != nullptr && tessera_row.node == nullptr)");
    writer.line("tessera_row.node = parent.remove_child(*tessera_row.item.root);");
    writer.close("");
    writer.close("");
    writer.line("const std::size_t tessera_old_count = " + count + ";");
    writer.line(std::string("std::vector<std::unique_ptr<tessera::ui::Node>> "
                            "tessera_old_nodes(tessera_old_count);"));
    writer.line("std::vector<" + item_type + "> tessera_old_items = std::move(" + items + ");");
    writer.line("std::vector<std::uint64_t> tessera_old_hashes = std::move(" + hashes + ");");
    writer.line("std::vector<bool> tessera_old_set = std::move(" + sets + ");");
    writer.line("std::vector<std::string> tessera_old_keys = std::move(" + keys + ");");
    writer.open("for (std::size_t tessera_slot = tessera_old_count; tessera_slot-- > 0;)");
    writer.line("tessera_old_nodes[tessera_slot] = "
                "parent.remove_child(*tessera_old_items[tessera_slot].root);");
    writer.close("");
    writer.line("const bool tessera_presence_skip = this->scheduler_ != nullptr && "
                "this->scheduler_->skip_animations();");
    writer.line("tessera::ui::ListKeyIndex tessera_old_index(tessera_old_keys);");
    writer.line("tessera::ui::ListKeySet tessera_seen_keys(tessera_position);");
    writer.line("std::vector<bool> tessera_reused(tessera_old_count);");
    writer.line("std::vector<std::string> tessera_next_keys(tessera_position);");
    writer.line("std::vector<" + item_type + "> tessera_next_items(tessera_position);");
    writer.line("std::vector<std::uint64_t> tessera_next_hashes(tessera_position);");
    writer.line("std::vector<bool> tessera_next_set(tessera_position);");
    writer.line("std::size_t tessera_next = 0;");
    writer.line("std::size_t tessera_id_bound = tessera_old_count + " + exiting +
                ".size() + tessera_position + 1;");
    writer.open("for (std::size_t tessera_slot = 0; tessera_slot < tessera_old_count; "
                "++tessera_slot)");
    writer.open("if (tessera_old_items[tessera_slot].id_slot >= tessera_id_bound)");
    writer.line("tessera_id_bound = tessera_old_items[tessera_slot].id_slot + 1;");
    writer.close("");
    writer.close("");
    writer.open("for (const auto& tessera_row : " + exiting + ")");
    writer.open("if (tessera_row.item.id_slot >= tessera_id_bound)");
    writer.line("tessera_id_bound = tessera_row.item.id_slot + 1;");
    writer.close("");
    writer.close("");
    writer.line("std::vector<bool> tessera_id_used(tessera_id_bound);");
    writer.open("for (std::size_t tessera_slot = 0; tessera_slot < tessera_old_count; "
                "++tessera_slot)");
    writer.line("tessera_id_used[tessera_old_items[tessera_slot].id_slot] = true;");
    writer.close("");
    writer.open("for (const auto& tessera_row : " + exiting + ")");
    writer.line("tessera_id_used[tessera_row.item.id_slot] = true;");
    writer.close("");
    writer.line("std::size_t tessera_id_cursor = 0;");
    writer.open("for (const " + list.element_cpp + "& " + list.item + " : " + source + ")");
    const ExprEmission key = emit_expr(*list.node->key, component, next_locals);
    if (!key.error.empty()) {
        return fail(error, "the key of `" + list.node->id + "`: " + key.error);
    }
    writer.line("std::string tessera_key = format_value(" + key.text + ");");
    writer.line("std::size_t tessera_match = tessera_old_count;");
    writer.open("if (const std::size_t tessera_claimed = tessera_old_index.take(tessera_key); "
                "tessera_claimed != tessera::ui::ListKeyIndex::kNone)");
    writer.line("tessera_reused[tessera_claimed] = true;");
    writer.line("tessera_match = tessera_claimed;");
    writer.close("");
    writer.open("if (tessera_seen_keys.contains(tessera_key))");
    writer.line("TESSERA_LIST_DUPLICATE_KEY(this, \"" + list.node->id + "\", tessera_key);");
    writer.line("tessera_key += \"#\" + std::to_string(tessera_next);");
    writer.close("");
    writer.open("if (tessera_match != tessera_old_count)");
    writer.line("tessera_next_items[tessera_next] = std::move(tessera_old_items[tessera_match]);");
    writer.line("tessera_next_hashes[tessera_next] = tessera_old_hashes[tessera_match];");
    writer.line("tessera_next_set[tessera_next] = tessera_old_set[tessera_match];");
    writer.line("parent.insert_child(insert_at + tessera_next, "
                "std::move(tessera_old_nodes[tessera_match]));");
    writer.close("");
    writer.line("else {");
    ++writer.indent;
    writer.line("std::size_t tessera_exiting_match = " + exiting + ".size();");
    writer.open("for (std::size_t tessera_i = 0; tessera_i < " + exiting +
                ".size(); "
                "++tessera_i)");
    writer.open("if (" + exiting + "[tessera_i].key == tessera_key)");
    writer.line("tessera_exiting_match = tessera_i;");
    writer.line("break;");
    writer.close("");
    writer.close("");
    writer.open("if (tessera_exiting_match != " + exiting + ".size())");
    writer.line(exiting_type + " tessera_revived = std::move(" + exiting +
                "[tessera_exiting_match]);");
    writer.line(exiting + ".erase(" + exiting +
                ".begin() + "
                "static_cast<std::ptrdiff_t>(tessera_exiting_match));");
    writer.line("tessera_next_items[tessera_next] = std::move(tessera_revived.item);");
    writer.line("tessera_next_hashes[tessera_next] = tessera_revived.hash;");
    writer.line("tessera_next_set[tessera_next] = tessera_revived.set;");
    writer.line("auto& tessera_revived_item = tessera_next_items[tessera_next];");
    writer.line("tessera_revived_item.presence = tessera::ui::PresenceSlot{};");
    writer.line("tessera_revived_item.presence.phase = tessera::ui::PresencePhase::Present;");
    writer.open("if (tessera_revived_item.root != nullptr)");
    writer.line("tessera::ui::presence_reverse(*tessera_revived_item.root);");
    writer.close("");
    emit_presence_item_unfreeze(writer, list, instances, "tessera_revived_item");
    writer.line("parent.insert_child(insert_at + tessera_next, "
                "std::move(tessera_revived.node));");
    writer.close("");
    writer.line("else {");
    ++writer.indent;
    writer.line("std::size_t tessera_id_slot = tessera_id_cursor;");
    writer.line("while (tessera_id_used[tessera_id_slot]) {");
    writer.line("    ++tessera_id_slot;");
    writer.line("}");
    writer.line("tessera_id_used[tessera_id_slot] = true;");
    writer.line("tessera_id_cursor = tessera_id_slot + 1;");
    writer.line("std::unique_ptr<tessera::ui::Node> tessera_built = build_item_" + ordinal + "(" +
                list.item + ", tessera_next, tessera_id_slot, tessera_next_items[tessera_next]);");
    writer.line("auto& tessera_built_item = tessera_next_items[tessera_next];");
    writer.line("tessera_built_item.root = tessera_built.get();");
    writer.line("tessera_next_hashes[tessera_next] = 0;");
    writer.line("tessera_next_set[tessera_next] = false;");
    writer.open("if (!tessera_presence_skip && !(tessera_presence_first && !" +
                std::string(list.node->presence->initial ? "true" : "false") + "))");
    writer.line("tessera_built_item.presence.phase = tessera::ui::PresencePhase::Entering;");
    writer.line("tessera_built_item.presence.await_style = true;");
    writer.line("tessera_built_item.presence.wait_hidden = false;");
    writer.line("tessera::ui::presence_enter(*tessera_built_item.root, false);");
    writer.close("");
    writer.line("else {");
    ++writer.indent;
    writer.line("tessera_built_item.presence.phase = tessera::ui::PresencePhase::Present;");
    writer.line("tessera_built_item.presence.await_style = false;");
    writer.line("tessera_built_item.presence.wait_hidden = false;");
    writer.line("tessera::ui::presence_become_present(*tessera_built_item.root);");
    writer.close("");
    writer.line("parent.insert_child(insert_at + tessera_next, std::move(tessera_built));");
    writer.close("");
    writer.close("");
    writer.line("tessera_next_keys[tessera_next] = std::move(tessera_key);");
    writer.line("tessera_seen_keys.add(tessera_next_keys[tessera_next]);");
    writer.line("++tessera_next;");
    writer.close("");
    writer.line("const std::uint32_t tessera_presence_timeout = this->scheduler_ != nullptr ? "
                "this->scheduler_->presence_limits().exit_timeout_ms : 1000u;");
    writer.open("for (std::size_t tessera_slot = 0; tessera_slot < tessera_old_count; "
                "++tessera_slot)");
    writer.open("if (tessera_reused[tessera_slot])");
    writer.line("continue;");
    writer.close("");
    writer.open("if (tessera_presence_skip || tessera_presence_timeout == 0u)");
    writer.open("if (tessera_old_nodes[tessera_slot] != nullptr)");
    writer.line("tessera::ui::presence_clear(*tessera_old_nodes[tessera_slot]);");
    emit_presence_item_cleanup(writer, list, instances, "tessera_old_items[tessera_slot]",
                               custom_elements);
    writer.close("");
    writer.close("");
    writer.line("else {");
    ++writer.indent;
    emit_presence_item_freeze(writer, list, instances, "tessera_old_items[tessera_slot]");
    writer.line(exiting_type + " tessera_exiting;");
    writer.line("tessera_exiting.key = std::move(tessera_old_keys[tessera_slot]);");
    writer.line("tessera_exiting.hash = tessera_old_hashes[tessera_slot];");
    writer.line("tessera_exiting.set = tessera_old_set[tessera_slot];");
    writer.line("tessera_exiting.item = std::move(tessera_old_items[tessera_slot]);");
    writer.line("tessera_exiting.node = std::move(tessera_old_nodes[tessera_slot]);");
    writer.line("tessera_exiting.slot.phase = tessera::ui::PresencePhase::Exiting;");
    writer.line("tessera_exiting.slot.exit_ms = 0.0;");
    writer.line("tessera_exiting.slot.exit_order = ++this->presence_exit_seq_;");
    writer.line("tessera_exiting.slot.await_style = true;");
    writer.open("if (tessera_exiting.item.root != nullptr)");
    writer.line(
        "tessera::ui::presence_begin_exit(*tessera_exiting.item.root, "
        "tessera::ui::PresenceLayout::" +
        std::string(list.node->presence->layout == ir::PresenceLayout::Pop ? "Pop" : "Keep") +
        ");");
    writer.close("");
    writer.line(exiting + ".push_back(std::move(tessera_exiting));");
    writer.close("");
    writer.close("");
    writer.line("const std::uint32_t tessera_presence_max_exiting = this->scheduler_ != nullptr ? "
                "this->scheduler_->presence_limits().max_exiting : 32u;");
    writer.open("while (" + exiting + ".size() > tessera_presence_max_exiting)");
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
    writer.open("if (tessera_row.item.root != nullptr)");
    writer.line("tessera::ui::presence_clear(*tessera_row.item.root);");
    writer.close("");
    emit_presence_item_cleanup(writer, list, instances, "tessera_row.item", custom_elements);
    writer.line("tessera_row.item.root = nullptr;");
    writer.line("tessera_row.node.reset();");
    writer.line(exiting + ".erase(" + exiting +
                ".begin() + "
                "static_cast<std::ptrdiff_t>(tessera_oldest));");
    writer.close("");
    writer.open("for (std::size_t tessera_i = 0; tessera_i < " + exiting +
                ".size(); "
                "++tessera_i)");
    writer.line("auto& tessera_row = " + exiting + "[tessera_i];");
    writer.open("if (tessera_row.node != nullptr)");
    writer.line("parent.insert_child(insert_at + tessera_next + tessera_i, "
                "std::move(tessera_row.node));");
    writer.close("");
    writer.close("");
    writer.line(items + " = std::move(tessera_next_items);");
    writer.line(hashes + " = std::move(tessera_next_hashes);");
    writer.line(sets + " = std::move(tessera_next_set);");
    writer.line(keys + " = std::move(tessera_next_keys);");
    writer.line(count + " = tessera_next;");
    writer.close("");
    writer.line("std::size_t tessera_slot = 0;");
    writer.open("for (const " + list.element_cpp + "& " + list.item + " : " + source + ")");
    writer.open("if (tessera_slot == " + count + ")");
    writer.line("break;");
    writer.close("");
    writer.line("apply_item_" + ordinal + "(tessera_slot, " + list.item + ", tessera_slot);");
    writer.line("++tessera_slot;");
    writer.close("");
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
