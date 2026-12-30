// SPDX-License-Identifier: MIT

// Generated C++ for VirtualList/VirtualGrid item templates (ir-v1.md section 3.5,
// virtualization-v1.md section 10). The collection is an ordinary container node; the item
// template's realized window is attached to it by apply_virtual_<n>(), which reuses the keyed-list
// emission shape: a bounded item table, key-first change detection, keyed node reuse and a
// hash-compared per-item content pass. The visible-range math itself belongs to the runtime
// (`tessera::ui::virtualization::ItemGeometry`), so the generated method receives the half-open
// [first, last) range from the host and never re-implements prefix sums.

#include "emit_virtual.hpp"
#include "expr/emit_expr.hpp"
#include "expr/value_ops.hpp"
#include "hooks/emit_item_instances.hpp"
#include "nodes/emit_item_captures.hpp"
#include "plan/emit_dynamic_plan_query.hpp"

#include <cstdint>
#include <optional>
#include <span>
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

// The item and index locals of one virtual template for the emitted C++ statements: the item is
// bound by `const T&` from the source list, the index is the absolute item index.
LocalBindings virtual_locals(const ListTemplate& collection, std::string_view index_cpp) {
    LocalBindings locals;
    locals.push_back(LocalBinding{collection.item, collection.item, collection.element_type});
    if (!collection.index.empty()) {
        locals.push_back(LocalBinding{collection.index, std::string(index_cpp), "int"});
    }
    return locals;
}

} // namespace

bool emit_apply_virtual(CppWriter& writer, const ir::Component& component,
                        std::span<const ir::RecordType> records, const ListTemplate& collection,
                        const std::vector<ComponentInstance>& instances,
                        const std::vector<EventAdapter>& adapters,
                        std::span<const CustomElementSite> custom_elements, std::string& error) {
    const std::string ordinal = std::to_string(collection.ordinal);
    const std::string container_ordinal = std::to_string(collection.container_ordinal);
    const std::string table = item_table_prefix(collection);
    const ir::Loop& loop = *collection.node->loop;
    writer.open("void " + component.name + "::apply_virtual_" + container_ordinal +
                "(std::size_t tessera_first, std::size_t tessera_last)");
    writer.line("// The realized range is computed by the host with");
    writer.line("// tessera::ui::virtualization::ItemGeometry (virtualization-v1.md section 4):");
    writer.line("// the generated code applies the window and never re-implements prefix sums.");
    writer.open("if (" + table + "_ == nullptr)");
    writer.line("return;");
    writer.close("");
    const ExprEmission source = emit_expr(*loop.source, component);
    if (!source.error.empty()) {
        return fail(error, "the source of `" + collection.node->id + "`: " + source.error);
    }
    writer.line("const auto& tessera_source = " + source.text + ";");
    writer.line("const std::size_t tessera_total = tessera_source.size();");
    writer.open("if (tessera_first > tessera_total)");
    writer.line("tessera_first = tessera_total;");
    writer.close("");
    writer.open("if (tessera_last > tessera_total)");
    writer.line("tessera_last = tessera_total;");
    writer.close("");
    writer.open("if (tessera_last < tessera_first)");
    writer.line("tessera_last = tessera_first;");
    writer.close("");
    const LocalBindings key_locals = virtual_locals(collection, "static_cast<int>(tessera_i)");
    writer.line("// Key/order hash first: an unchanged window allocates nothing and touches no "
                "node.");
    writer.line("std::uint64_t tessera_order = tessera::ui::kEffectHashSeed;");
    writer.line("std::size_t tessera_window = 0;");
    writer.open("for (std::size_t tessera_i = tessera_first; tessera_i < tessera_last; "
                "++tessera_i)");
    writer.line("const " + collection.element_cpp + "& " + collection.item +
                " = tessera_source[tessera_i];");
    if (!emit_value_ops(writer, *collection.node->key, component, records, key_locals,
                        "tessera_order", "", error)) {
        return false;
    }
    writer.line("++tessera_window;");
    writer.close("");
    writer.line("tessera_order = tessera::ui::effect_hash(tessera_order, "
                "static_cast<int>(tessera_first));");
    writer.line("tessera_order = tessera::ui::effect_hash(tessera_order, "
                "static_cast<int>(tessera_window));");
    writer.open("if (!" + table + "_order_set_ || tessera_order != " + table + "_order_hash_)");
    writer.line(table + "_order_set_ = true;");
    writer.line(table + "_order_hash_ = tessera_order;");
    writer.line(
        "// Take over the current window: its items, hashes and keys become the reuse pool.");
    writer.line("const std::size_t tessera_old_count = " + table + "_count_;");
    writer.line("std::vector<std::unique_ptr<tessera::ui::Node>> tessera_old_nodes("
                "tessera_old_count);");
    writer.line("std::vector<Item_" + ordinal + "> tessera_old_items = std::move(" + table +
                "_items_);");
    writer.line("std::vector<std::uint64_t> tessera_old_hashes = std::move(" + table +
                "_hashes_);");
    writer.line("std::vector<bool> tessera_old_set = std::move(" + table + "_set_);");
    writer.line("std::vector<std::string> tessera_old_keys = std::move(" + table + "_keys_);");
    writer.open("for (std::size_t tessera_slot = 0; tessera_slot < tessera_old_count; "
                "++tessera_slot)");
    writer.line("tessera_old_nodes[tessera_slot] = " + table +
                "_->remove_child(*tessera_old_items[tessera_slot].root);");
    writer.close("");
    writer.line("// The new window is sized to the realized range: there is no item cap.");
    writer.line("std::vector<bool> tessera_reused(tessera_old_count);");
    writer.line("std::vector<std::string> tessera_next_keys(tessera_window);");
    writer.line("std::vector<Item_" + ordinal + "> tessera_next_items(tessera_window);");
    writer.line("std::vector<std::uint64_t> tessera_next_hashes(tessera_window);");
    writer.line("std::vector<bool> tessera_next_set(tessera_window);");
    writer.line("std::size_t tessera_next = 0;");
    // A reused row keeps the slot it was built with, which a removal or insertion above it leaves
    // equal to the index of a different row.
    writer.line("std::size_t tessera_spare_slot = tessera_total;");
    writer.line(
        "const auto tessera_slot_held = [&tessera_old_items](std::size_t tessera_id_slot) {");
    ++writer.indent;
    writer.line("for (const Item_" + ordinal + "& tessera_old : tessera_old_items) {");
    writer.line("    if (tessera_old.id_slot == tessera_id_slot) { return true; }");
    writer.line("}");
    writer.line("return false;");
    --writer.indent;
    writer.line("};");
    writer.open("for (std::size_t tessera_i = tessera_first; tessera_i < tessera_last; "
                "++tessera_i)");
    writer.line("const " + collection.element_cpp + "& " + collection.item +
                " = tessera_source[tessera_i];");
    const ExprEmission key = emit_expr(*collection.node->key, component, key_locals);
    if (!key.error.empty()) {
        return fail(error, "the key of `" + collection.node->id + "`: " + key.error);
    }
    writer.line("std::string tessera_key = format_value(" + key.text + ");");
    writer.line("std::size_t tessera_match = tessera_old_count;");
    writer.open("for (std::size_t tessera_slot = 0; tessera_slot < tessera_old_count; "
                "++tessera_slot)");
    writer.open("if (!tessera_reused[tessera_slot] && tessera_old_keys[tessera_slot] == "
                "tessera_key)");
    writer.line("tessera_reused[tessera_slot] = true;");
    writer.line("tessera_match = tessera_slot;");
    writer.line("break;");
    writer.close("");
    writer.close("");
    writer.open("if (tessera_match != tessera_old_count)");
    writer.line("// Reuse: the subtree, its text pointers and its content hash move to the new "
                "slot.");
    // A record that owns component instances or item-scoped event adapters (unique_ptr members)
    // moves; a plain one copies.
    writer.line(std::string("tessera_next_items[tessera_next] = ") +
                (collection.instance_ordinals.empty() && collection.inner_lists.empty() &&
                         !template_has_item_captures(collection, adapters)
                     ? "tessera_old_items[tessera_match];"
                     : "std::move(tessera_old_items[tessera_match]);"));
    writer.line("tessera_next_hashes[tessera_next] = tessera_old_hashes[tessera_match];");
    writer.line("tessera_next_set[tessera_next] = tessera_old_set[tessera_match];");
    writer.line(table + "_->insert_child(tessera_next, "
                        "std::move(tessera_old_nodes[tessera_match]));");
    writer.close("");
    writer.line("else {");
    ++writer.indent;
    writer.line("// The absolute item index is the NodeId slot, so an item keeps its id across "
                "scrolls. A row");
    writer.line("// that already holds it keeps it, and the new one takes a slot past the "
                "source.");
    writer.line("std::size_t tessera_id_slot = tessera_i;");
    writer.open("if (tessera_slot_held(tessera_id_slot))");
    writer.open("while (tessera_slot_held(tessera_spare_slot))");
    writer.line("++tessera_spare_slot;");
    writer.close("");
    writer.line("tessera_id_slot = tessera_spare_slot++;");
    writer.close("");
    writer.line("std::unique_ptr<tessera::ui::Node> tessera_built = build_item_" + ordinal + "(" +
                collection.item +
                ", tessera_i, tessera_id_slot, tessera_next_items[tessera_next]);");
    writer.line("tessera_next_items[tessera_next].root = tessera_built.get();");
    writer.line("tessera_next_hashes[tessera_next] = 0;");
    writer.line("tessera_next_set[tessera_next] = false;");
    writer.line(table + "_->insert_child(tessera_next, std::move(tessera_built));");
    --writer.indent;
    writer.line("}");
    writer.line("tessera_next_keys[tessera_next] = std::move(tessera_key);");
    writer.line("++tessera_next;");
    writer.close("");
    emit_item_teardown(writer, collection, instances);
    if (list_has_custom_elements(custom_elements, collection)) {
        writer.open("for (std::size_t tessera_slot = 0; tessera_slot < tessera_old_count; "
                    "++tessera_slot)");
        writer.line("if (tessera_reused[tessera_slot]) { continue; }");
        emit_custom_element_item_detach(writer, custom_elements, collection,
                                        "tessera_old_items[tessera_slot]");
        writer.close("");
    }
    writer.line("// Publish the new window; vector sizes track the live count, so no stale slot "
                "can match a removed key.");
    writer.line(table + "_items_ = std::move(tessera_next_items);");
    writer.line(table + "_hashes_ = std::move(tessera_next_hashes);");
    writer.line(table + "_set_ = std::move(tessera_next_set);");
    writer.line(table + "_keys_ = std::move(tessera_next_keys);");
    writer.line(table + "_count_ = tessera_next;");
    writer.line(table + "_first_ = tessera_first;");
    writer.close("");
    writer.line("// Content pass: always runs, hash-compared per item, so an unchanged item marks "
                "nothing dirty.");
    writer.line("std::size_t tessera_slot = 0;");
    writer.open("for (std::size_t tessera_i = tessera_first; tessera_i < tessera_last; "
                "++tessera_i)");
    writer.open("if (tessera_slot == " + table + "_count_)");
    writer.line("break;");
    writer.close("");
    writer.line("apply_item_" + ordinal + "(tessera_slot, tessera_source[tessera_i], tessera_i);");
    writer.line("++tessera_slot;");
    writer.close("");
    writer.close("");
    writer.line("");
    return true;
}

} // namespace tessera::compiler::codegen::internal
