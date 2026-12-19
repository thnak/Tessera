// SPDX-License-Identifier: MIT

// Retained per-item slot lists (issue #1191): `apply_slot_list_<host>` reconciles one outer
// item's inner list inside its callee's Slot parent, over the inner table the outer item record
// owns. The reconcile is the eager keyed list of emit_list.cpp with the table redirected into
// the record and the parent/insert position resolved through the per-item instance's slot
// accessors; there is no parking, windowing or derived source in this shape (the plan rejects
// them by name). Inner rows build through emit_node in item mode against the outer item's inner
// record, with both loop levels visible; their content pass runs here per live row.

#include "emit_item_captures.hpp"
#include "emit_slot_list.hpp"
#include "expr/emit_expr.hpp"
#include "hooks/emit_item_instances.hpp"
#include "plan/emit_dynamic_plan_query.hpp"
#include "props/emit_props.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

// Builds one inner row into `writer` at the current indent (inside the reconcile's else arm):
// `tessera_next_inner` is the inner record, `tessera_inner_id_slot`/`tessera_inner_index` the
// row's slot and position, and both loop levels are visible as locals. The built row is
// inserted by the caller at the deterministic position.
bool emit_build_inner_row(CppWriter& writer, const ir::Component& component,
                          const ir::IrModule& module, const DynamicPlan& plan,
                          const ListTemplate& outer_template, const ListTemplate& inner,
                          const LocalBindings& outer_locals,
                          const std::vector<EventAdapter>& adapters,
                          const std::vector<DynamicText>& dynamic_text,
                          const std::vector<DynamicMetadata>& dynamic_metadata,
                          const std::vector<ControlledInput>& controlled_inputs,
                          const std::vector<ComponentInstance>& instances, std::string& error) {
    (void)outer_template;
    writer.line("// `" + inner.node->id +
                "` retained inner row: built in item mode against this item's inner record "
                "(#1191).");
    const LocalBindings inner_locals = list_locals(inner, "static_cast<int>(tessera_inner_index)");
    LocalBindings locals = outer_locals;
    locals.insert(locals.end(), inner_locals.begin(), inner_locals.end());
    NodeEmitState state{component,        adapters,          dynamic_text,
                        dynamic_metadata, controlled_inputs, &plan};
    state.locals = &locals;
    state.text_sites = &inner.text_sites;
    state.metadata_sites = &inner.metadata_sites;
    state.index_expr = "tessera_out.id_slot";
    state.inner_slot_expr = "tessera_inner_id_slot";
    state.text_out = "tessera_next_inner.texts";
    state.metadata_out = "tessera_next_inner.meta_nodes";
    state.module = &module;
    state.instances = &instances;
    state.capture_adapters = &adapters;
    state.item_out = "tessera_next_inner";
    state.next_id = inner.ordinal;
    state.next_var = inner.ordinal;
    writer.line("tessera_next_inner.id_slot = tessera_inner_id_slot;");
    std::string root;
    if (!emit_node(writer, *inner.node, state, root, error)) {
        return false;
    }
    writer.line("tessera_next_inner.root = " + root + ".get();");
    writer.line("parent.insert_child(position + tessera_next, std::move(" + root + "));");
    return true;
}

// The inner rows' per-row content pass, inline at the current indent: conditional groups of the
// inner template first (per inner record), then the hash-guarded text/metadata re-apply. Runs
// regardless of whether the reconcile above changed the key order, exactly like the outer
// list's content pass.
bool emit_inner_content_pass(CppWriter& writer, const ir::Component& component,
                             std::span<const ir::RecordType> records, const DynamicPlan& plan,
                             const ListTemplate& inner, const std::string& holder,
                             const LocalBindings& outer_locals, std::string& error) {
    writer.line("// Inner content pass: hash-compared per row, so an unchanged row marks "
                "nothing dirty.");
    writer.line("std::size_t tessera_inner_slot = 0;");
    writer.open("for (const " + inner.element_cpp + "& " + inner.item + " : " + [&] {
        const ExprEmission e = emit_expr(*inner.node->loop->source, component, outer_locals);
        return e.error.empty() ? e.text : std::string("/*source*/");
    }() + ")");
    writer.open("if (tessera_inner_slot == " + holder + "_count)");
    writer.line("break;");
    writer.close("");
    for (const DynamicGroup& group : plan.groups) {
        if (group.template_ordinal != inner.ordinal || group.slot_list) {
            continue;
        }
        writer.line("apply_item_children_" + std::to_string(group.parent_ordinal) + "(" + holder +
                    "_items[tessera_inner_slot], " + inner.item + ", tessera_inner_slot);");
    }
    const LocalBindings inner_locals = list_locals(inner, "static_cast<int>(tessera_inner_slot)");
    LocalBindings locals = outer_locals;
    locals.insert(locals.end(), inner_locals.begin(), inner_locals.end());
    writer.line("std::uint64_t tessera_hash = tessera::ui::kEffectHashSeed;");
    for (const ListTextSite& site : inner.text_sites) {
        if (!emit_value_ops(writer, *site.text, component, records, locals, "tessera_hash", "",
                            error)) {
            return false;
        }
    }
    for (const ListMetadataSite& site : inner.metadata_sites) {
        if (!emit_value_ops(writer, *site.value, component, records, locals, "tessera_hash", "",
                            error)) {
            return false;
        }
    }
    writer.open("if (!" + holder + "_set[tessera_inner_slot] || tessera_hash != " + holder +
                "_hashes[tessera_inner_slot])");
    writer.line(holder + "_set[tessera_inner_slot] = true;");
    writer.line(holder + "_hashes[tessera_inner_slot] = tessera_hash;");
    const std::string record = holder + "_items[tessera_inner_slot]";
    for (const ListTextSite& site : inner.text_sites) {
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
    writer.close("");
    writer.line("++tessera_inner_slot;");
    writer.close("");
    return true;
}

} // namespace

bool emit_apply_slot_list(CppWriter& writer, const ir::Component& component,
                          const ir::IrModule& module, std::span<const ir::RecordType> records,
                          const DynamicPlan& plan, const ListTemplate& outer,
                          const ListTemplate& inner_template,
                          const std::vector<EventAdapter>& adapters,
                          const std::vector<DynamicText>& dynamic_text,
                          const std::vector<DynamicMetadata>& dynamic_metadata,
                          const std::vector<ControlledInput>& controlled_inputs,
                          const std::vector<ComponentInstance>& instances, std::string& error) {
    const unsigned inner_ordinal = inner_template.ordinal;
    const ListTemplate* inner = &inner_template;
    if (inner == nullptr || inner->node == nullptr || !inner->node->loop.has_value()) {
        return fail(error, "a retained slot-list walk has no inner template");
    }
    const std::string table = slot_list_table_prefix(inner_ordinal);
    const std::string holder = "tessera_out." + table;
    const std::string inner_ordinal_text = std::to_string(inner_ordinal);
    writer.open("void " + component.name + "::apply_slot_list_" + inner_ordinal_text + "(Item_" +
                std::to_string(outer.ordinal) +
                "& tessera_out, tessera::ui::Node& parent, std::size_t position, const " +
                outer.element_cpp + "& " + outer.item + ", std::size_t tessera_index)");
    writer.line("(void)" + outer.item + ";");
    writer.line("(void)tessera_index;");
    writer.line("// Retained inner list of this item's slot (#1191): reconcile at the walk's "
                "deterministic position, over this item's own inner table.");
    const LocalBindings outer_locals = list_locals(outer, "static_cast<int>(tessera_index)");
    const ir::Expr& source_expr = *inner->node->loop->source;
    const ExprEmission emission = emit_expr(source_expr, component, outer_locals);
    if (!emission.error.empty()) {
        return fail(error, "the source of `" + inner->node->id + "`: " + emission.error);
    }
    const std::string source = emission.text;
    const LocalBindings key_locals_all = [&] {
        LocalBindings locals = outer_locals;
        const LocalBindings inner_locals =
            list_locals(*inner, "static_cast<int>(tessera_inner_pos)");
        locals.insert(locals.end(), inner_locals.begin(), inner_locals.end());
        return locals;
    }();
    writer.line("std::uint64_t tessera_order = tessera::ui::kEffectHashSeed;");
    writer.line("std::size_t tessera_inner_pos = 0;");
    writer.open("for (const " + inner->element_cpp + "& " + inner->item + " : " + source + ")");
    writer.line("(void)" + inner->item + ";");
    if (!emit_value_ops(writer, *inner->node->key, component, records, key_locals_all,
                        "tessera_order", "", error)) {
        return false;
    }
    writer.line("++tessera_inner_pos;");
    writer.close("");
    writer.open("if (!" + holder + "_order_set || tessera_order != " + holder + "_order_hash)");
    writer.line(holder + "_order_set = true;");
    writer.line(holder + "_order_hash = tessera_order;");
    writer.line("const std::size_t tessera_old_count = " + holder + "_count;");
    writer.line("std::vector<std::unique_ptr<tessera::ui::Node>> "
                "tessera_old_nodes(tessera_old_count);");
    writer.line("std::vector<Item_" + inner_ordinal_text + "> tessera_old_items = std::move(" +
                holder + "_items);");
    writer.line("std::vector<std::uint64_t> tessera_old_hashes = std::move(" + holder +
                "_hashes);");
    writer.line("std::vector<bool> tessera_old_set = std::move(" + holder + "_set);");
    writer.line("std::vector<std::string> tessera_old_keys = std::move(" + holder + "_keys);");
    writer.open("for (std::size_t tessera_s = tessera_old_count; tessera_s-- > 0;)");
    writer.line("tessera_old_nodes[tessera_s] = "
                "parent.remove_child(*tessera_old_items[tessera_s].root);");
    writer.close("");
    writer.line("tessera::ui::ListKeyIndex tessera_old_index(tessera_old_keys);");
    writer.line("tessera::ui::ListKeySet tessera_seen_keys(tessera_inner_pos);");
    writer.line("std::vector<bool> tessera_reused(tessera_old_count);");
    writer.line("std::vector<std::string> tessera_next_keys(tessera_inner_pos);");
    writer.line("std::vector<Item_" + inner_ordinal_text +
                "> tessera_next_items(tessera_inner_pos);");
    writer.line("std::vector<std::uint64_t> tessera_next_hashes(tessera_inner_pos);");
    writer.line("std::vector<bool> tessera_next_set(tessera_inner_pos);");
    writer.line("std::size_t tessera_next = 0;");
    writer.line("std::size_t tessera_id_bound = tessera_old_count + tessera_inner_pos + 1;");
    writer.open("for (std::size_t tessera_s = 0; tessera_s < tessera_old_count; ++tessera_s)");
    writer.open("if (tessera_old_items[tessera_s].id_slot >= tessera_id_bound)");
    writer.line("tessera_id_bound = tessera_old_items[tessera_s].id_slot + 1;");
    writer.close("");
    writer.close("");
    writer.line("std::vector<bool> tessera_id_used(tessera_id_bound);");
    writer.open("for (std::size_t tessera_s = 0; tessera_s < tessera_old_count; ++tessera_s)");
    writer.line("tessera_id_used[tessera_old_items[tessera_s].id_slot] = true;");
    writer.close("");
    writer.line("std::size_t tessera_id_cursor = 0;");
    writer.open("for (const " + inner->element_cpp + "& " + inner->item + " : " + source + ")");
    const LocalBindings next_locals = [&] {
        LocalBindings locals = outer_locals;
        const LocalBindings inner_locals = list_locals(*inner, "static_cast<int>(tessera_next)");
        locals.insert(locals.end(), inner_locals.begin(), inner_locals.end());
        return locals;
    }();
    const ExprEmission key = emit_expr(*inner->node->key, component, next_locals);
    if (!key.error.empty()) {
        return fail(error, "the key of `" + inner->node->id + "`: " + key.error);
    }
    writer.line("std::string tessera_key = format_value(" + key.text + ");");
    writer.line("std::size_t tessera_match = tessera_old_count;");
    writer.open("if (const std::size_t tessera_claimed = tessera_old_index.take(tessera_key); "
                "tessera_claimed != tessera::ui::ListKeyIndex::kNone)");
    writer.line("tessera_reused[tessera_claimed] = true;");
    writer.line("tessera_match = tessera_claimed;");
    writer.close("");
    writer.open("if (tessera_seen_keys.contains(tessera_key))");
    writer.line("TESSERA_LIST_DUPLICATE_KEY(this, \"" + inner->node->id + "\", tessera_key);");
    writer.line("tessera_key += \"#\" + std::to_string(tessera_next);");
    writer.close("");
    writer.open("if (tessera_match != tessera_old_count)");
    writer.line("tessera_next_items[tessera_next] = std::move(tessera_old_items[tessera_match]);");
    writer.line("tessera_next_hashes[tessera_next] = tessera_old_hashes[tessera_match];");
    writer.line("tessera_next_set[tessera_next] = tessera_old_set[tessera_match];");
    writer.line("parent.insert_child(position + tessera_next, "
                "std::move(tessera_old_nodes[tessera_match]));");
    writer.close("");
    writer.line("else {");
    ++writer.indent;
    writer.line("std::size_t tessera_inner_id_slot = tessera_id_cursor;");
    writer.line("while (tessera_id_used[tessera_inner_id_slot]) {");
    writer.line("    ++tessera_inner_id_slot;");
    writer.line("}");
    writer.line("tessera_id_used[tessera_inner_id_slot] = true;");
    writer.line("tessera_id_cursor = tessera_inner_id_slot + 1;");
    writer.line("Item_" + inner_ordinal_text +
                "& tessera_next_inner = tessera_next_items[tessera_next];");
    writer.line("std::size_t tessera_inner_index = tessera_next;");
    // The inner index local is read only when the inner template declares an index; marking it
    // used keeps an index-less row warning-clean (the outer builders do the same).
    writer.line("(void)tessera_inner_index;");
    if (!emit_build_inner_row(writer, component, module, plan, outer, *inner, outer_locals,
                              adapters, dynamic_text, dynamic_metadata, controlled_inputs,
                              instances, error)) {
        return false;
    }
    writer.line("tessera_next_hashes[tessera_next] = 0;");
    writer.line("tessera_next_set[tessera_next] = false;");
    --writer.indent;
    writer.line("}");
    writer.line("tessera_next_keys[tessera_next] = std::move(tessera_key);");
    writer.line("tessera_seen_keys.add(tessera_next_keys[tessera_next]);");
    writer.line("++tessera_next;");
    writer.close("");
    // Teardown of dropped inner rows' instances, mirroring the outer list's (emit_item_teardown):
    // a removed inner key leaves the scheduler/behavior router before its subtree dies.
    emit_item_teardown(writer, *inner, instances);
    writer.line("// Publish the new table; vector sizes track the live count.");
    writer.line(holder + "_items = std::move(tessera_next_items);");
    writer.line(holder + "_hashes = std::move(tessera_next_hashes);");
    writer.line(holder + "_set = std::move(tessera_next_set);");
    writer.line(holder + "_keys = std::move(tessera_next_keys);");
    writer.line(holder + "_count = tessera_next;");
    writer.close("");
    if (!emit_inner_content_pass(writer, component, records, plan, *inner, holder, outer_locals,
                                 error)) {
        return false;
    }
    writer.close("");
    writer.line("");
    return true;
}

// Issue #1191: retained inner records come first, so an outer `Item_<n>` can hold its inner
// table by value. An inner template keeps the ordinary item-record shape (texts, metadata,
// branch slots, group parents, instances); only its ownership differs. Split out of
// emit_dynamic_header.cpp at its size budget.
void emit_retained_inner_item_structs(CppWriter& writer, const DynamicPlan& plan,
                                      const std::vector<ComponentInstance>& instances,
                                      const std::vector<EventAdapter>* adapters) {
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
            const std::string ordinal = std::to_string(inner->ordinal);
            writer.line("// Retained inner list of `node::" + std::to_string(list.ordinal) +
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
                    const std::string branch = std::to_string(child.ordinal);
                    writer.line("std::unique_ptr<tessera::ui::Node> branch_" + branch + "_owned;");
                    writer.line("tessera::ui::Node* branch_" + branch + "_node = nullptr;");
                    writer.line("std::uint64_t branch_" + branch + "_hash = 0;");
                    writer.line("bool branch_" + branch + "_set = false;");
                    writer.line("bool branch_" + branch + "_present = false;");
                }
                writer.line("tessera::ui::Node* group_parent_" +
                            std::to_string(group.parent_ordinal) + " = nullptr;");
            }
            for (const ComponentInstance& instance : instances) {
                if (instance.template_ordinal != inner->ordinal) {
                    continue;
                }
                writer.line("std::unique_ptr<" + instance.type_name + "> child_" +
                            std::to_string(instance.ordinal) + ";");
                for (const PropBinding& binding : instance.props) {
                    if (prop_guard(binding.type) == PropGuard::Value || !binding.captures.empty()) {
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
}

// Issue #1191: inside an item builder the slot list is retained per outer item. It builds
// nothing here; the retained walk reconciles it inside the callee's Slot parent. The caller
// has already established `state.item_out` is the item being built.
void emit_retained_slot_list_entry(CppWriter& writer, const ir::Node& child, unsigned ordinal,
                                   const ListTemplate& list, NodeEmitState& state) {
    writer.line("// " + child.id +
                " is a retained list template in slot content (#1191): "
                "apply_slot_list_" +
                std::to_string(ordinal) + "() reconciles it per outer item inside the callee");
    state.next_id = list.subtree_end;
    state.next_var = list.subtree_end;
}

} // namespace tessera::compiler::codegen::internal
