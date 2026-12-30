// SPDX-License-Identifier: MIT

// The per-item component instances of a list template: which owners have any, and the loops that
// forward a lifecycle, behavior or accelerator call to each live item's instance
// (docs/design/compiler-node-state.md section 3).

#include "emit_item_instances.hpp"
#include "plan/emit_dynamic_plan_query.hpp"
#include "plan/emit_nested.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

namespace {

// Opens the loops over every live record of `list`, naming the record `tessera_slot`: one loop for
// a top-level list, the outer records and then this table inside each for an inner list. Returns
// how many `close_loops` must close.
unsigned open_record_loop(CppWriter& writer, const ListTemplate& list, bool reverse) {
    const auto open = [&writer, reverse](const std::string& table, const std::string& index,
                                         const std::string& record) {
        if (reverse) {
            writer.open("for (std::size_t " + index + " = " + table + ".size(); " + index +
                        "-- > 0;)");
        } else {
            writer.open("for (std::size_t " + index + " = 0; " + index + " < " + table +
                        ".size(); ++" + index + ")");
        }
        writer.line("auto& " + record + " = " + table + "[" + index + "];");
    };
    if (list.outer_ordinal == 0) {
        open(item_table_prefix(list) + "_items_", "tessera_item", "tessera_slot");
        return 1;
    }
    open(list.outer_table + "_items_", "tessera_group", "tessera_row");
    open("tessera_row.list_" + std::to_string(list.ordinal) + "_items", "tessera_item",
         "tessera_slot");
    return 2;
}

void close_loops(CppWriter& writer, unsigned loops) {
    for (unsigned i = 0; i < loops; ++i) {
        writer.close("");
    }
}

} // namespace

bool plan_has_item_instances(const DynamicPlan& plan) {
    for (const ListTemplate& list : plan.lists) {
        if (!list.instance_ordinals.empty()) {
            return true;
        }
    }
    return false;
}

bool instance_has_behaviors(const std::vector<ComponentInstance>& instances, unsigned ordinal) {
    for (const ComponentInstance& instance : instances) {
        if (instance.ordinal == ordinal) {
            // Focus-only instances join the attach/detach pass too: it lends them the router's
            // FocusManager, which their focus actions need, exactly like a behavior needs the
            // router itself.
            return instance.behaviors || instance.focus;
        }
    }
    return false;
}

namespace {

// Unmounts the component instances of one dropped record.
void emit_record_teardown(CppWriter& writer, const std::vector<unsigned>& ordinals,
                          const std::vector<ComponentInstance>& instances,
                          const std::string& record) {
    for (const unsigned instance_ordinal : ordinals) {
        const std::string field = record + ".child_" + std::to_string(instance_ordinal);
        writer.open("if (" + field + " != nullptr)");
        if (instance_has_behaviors(instances, instance_ordinal)) {
            writer.line("if (behavior_router_ != nullptr) { " + field + "->detach_behaviors(); }");
        }
        writer.line("if (mounted_) { " + field + "->unmount(); }");
        writer.line("if (scheduler_ != nullptr) { " + field +
                    "->detach_scheduler(*scheduler_); "
                    "}");
        writer.close("");
    }
}

} // namespace

void emit_item_teardown(CppWriter& writer, const ListTemplate& list,
                        const std::vector<ComponentInstance>& instances) {
    // A removed key drops its record: unmount its component instances (cleanups) and leave the
    // owner's scheduler before the subtree dies (docs/design/compiler-node-state.md section 3).
    // A removed outer record takes the instances of its inner rows with it.
    if (list.instance_ordinals.empty() && !has_inner_instances(list)) {
        return;
    }
    writer.open("for (std::size_t tessera_slot = 0; tessera_slot < tessera_old_count; "
                "++tessera_slot)");
    writer.open("if (tessera_reused[tessera_slot])");
    writer.line("continue;");
    writer.close("");
    const std::string record = "tessera_old_items[tessera_slot]";
    emit_record_teardown(writer, list.instance_ordinals, instances, record);
    for_each_inner_instance_row(writer, list, record,
                                [&](const std::string& row, const std::vector<unsigned>& ordinals) {
                                    emit_record_teardown(writer, ordinals, instances, row);
                                });
    writer.close("");
}

void emit_item_context_seed(CppWriter& writer, const std::vector<ItemContext>& contexts,
                            const std::string& field) {
    for (const ItemContext& context : contexts) {
        writer.line("if (this->" + context.member + ") { " + field + "->" + context.setter +
                    "(*this->" + context.member + "); }");
    }
}

namespace {

void emit_record_revive(CppWriter& writer, const std::vector<unsigned>& ordinals,
                        const std::vector<ComponentInstance>& instances, const std::string& item) {
    // A parked row was unmounted and left the scheduler; it rejoins as a newly built item does.
    for (const unsigned instance_ordinal : ordinals) {
        const std::string field = item + ".child_" + std::to_string(instance_ordinal);
        bool services = false;
        const std::vector<ItemContext>* contexts = nullptr;
        for (const ComponentInstance& instance : instances) {
            if (instance.ordinal == instance_ordinal) {
                services = instance.services;
                contexts = &instance.item_contexts;
            }
        }
        writer.open("if (" + field + " != nullptr)");
        if (contexts != nullptr) {
            // A parked row missed the pushes made while it was out of the table.
            emit_item_context_seed(writer, *contexts, field);
        }
        if (services) {
            writer.line("if (this->mounted_) { tessera::appfw::mount_child(*" + field +
                        ", this->mount_context_); }");
        } else {
            writer.line("if (this->mounted_) { " + field + "->mount(); }");
        }
        writer.line("if (this->scheduler_ != nullptr) { " + field +
                    "->attach_scheduler(*this->scheduler_); }");
        if (instance_has_behaviors(instances, instance_ordinal)) {
            writer.line("if (this->behavior_router_ != nullptr) { " + field +
                        "->attach_behaviors(*this->behavior_router_); }");
        }
        writer.close("");
    }
}

} // namespace

void emit_item_revive(CppWriter& writer, const ListTemplate& list,
                      const std::vector<ComponentInstance>& instances, const std::string& item) {
    emit_record_revive(writer, list.instance_ordinals, instances, item);
    for_each_inner_instance_row(writer, list, item,
                                [&](const std::string& row, const std::vector<unsigned>& ordinals) {
                                    emit_record_revive(writer, ordinals, instances, row);
                                });
}

void emit_parked_id_bound(CppWriter& writer, const ListTemplate& list) {
    if (!list_parks_rows(list)) {
        return;
    }
    const std::string ordinal = std::to_string(list.ordinal);
    writer.line("list_" + ordinal + "_parked_.for_each([&](const Parked_" + ordinal +
                "& tessera_row) {");
    writer.line("    if (tessera_row.item.id_slot >= tessera_id_bound) {");
    writer.line("        tessera_id_bound = tessera_row.item.id_slot + 1;");
    writer.line("    }");
    writer.line("});");
}

void emit_parked_id_used(CppWriter& writer, const ListTemplate& list) {
    if (!list_parks_rows(list)) {
        return;
    }
    const std::string ordinal = std::to_string(list.ordinal);
    writer.line("list_" + ordinal + "_parked_.for_each([&](const Parked_" + ordinal +
                "& tessera_row) { tessera_id_used[tessera_row.item.id_slot] = true; });");
    writer.line("Parked_" + ordinal + " tessera_revived;");
}

void emit_item_revive_branch(CppWriter& writer, const ListTemplate& list,
                             const std::vector<ComponentInstance>& instances,
                             const std::string& at_base, bool has_custom_elements) {
    if (!list_parks_rows(list)) {
        return;
    }
    const std::string ordinal = std::to_string(list.ordinal);
    writer.line("else if (list_" + ordinal + "_parked_.take(tessera_key, tessera_revived)) {");
    ++writer.indent;
    writer.line(
        "// Revive: the row the filter removed returns with its subtree, its instance state "
        "and its content hashes; the content pass below applies any changed value.");
    if (has_custom_elements) {
        writer.line("// The revived row's elements stay hosted (parked until sync_elements "
                    "unparks them).");
        writer.line("tessera_revived.keep_elements();");
    }
    writer.line("tessera_next_items[tessera_next] = std::move(tessera_revived.item);");
    writer.line("tessera_next_hashes[tessera_next] = tessera_revived.hash;");
    writer.line("tessera_next_set[tessera_next] = tessera_revived.set;");
    emit_item_revive(writer, list, instances, "tessera_next_items[tessera_next]");
    writer.line("parent.insert_child(" + at_base +
                " + tessera_next, std::move(tessera_revived.node));");
    --writer.indent;
    writer.line("}");
}

void emit_item_park(CppWriter& writer, const ListTemplate& list,
                    std::span<const CustomElementSite> custom_elements) {
    const std::string ordinal = std::to_string(list.ordinal);
    // The pass count and the live peak size the table's bound and age rule (ADR-095 amendment).
    writer.line("list_" + ordinal + "_parked_.begin_pass(tessera_old_count, tessera_next);");
    writer.line("// A removed row is kept, already unmounted, for its key's return.");
    writer.open("for (std::size_t tessera_slot = 0; tessera_slot < tessera_old_count; "
                "++tessera_slot)");
    writer.open("if (tessera_reused[tessera_slot])");
    writer.line("continue;");
    writer.close("");
    writer.line("Parked_" + ordinal + " tessera_parked;");
    writer.line("tessera_parked.node = std::move(tessera_old_nodes[tessera_slot]);");
    writer.line("tessera_parked.item = std::move(tessera_old_items[tessera_slot]);");
    writer.line("tessera_parked.hash = tessera_old_hashes[tessera_slot];");
    writer.line("tessera_parked.set = tessera_old_set[tessera_slot];");
    emit_custom_element_parked_nodes(writer, custom_elements, list);
    writer.line("list_" + ordinal +
                "_parked_.park(std::move(tessera_old_keys[tessera_slot]), "
                "std::move(tessera_parked));");
    writer.close("");
}

void emit_item_instance_calls(CppWriter& writer, const DynamicPlan& plan, std::string_view method,
                              std::string_view argument, bool reverse,
                              const std::vector<ComponentInstance>* only_behaviors,
                              const std::vector<ComponentInstance>* mount_context) {
    const auto forwards_context = [&](unsigned ordinal) {
        return mount_context != nullptr && method == "mount" &&
               std::any_of(mount_context->begin(), mount_context->end(),
                           [&](const ComponentInstance& instance) {
                               return instance.ordinal == ordinal && instance.services;
                           });
    };
    for (const ListTemplate& list : plan.lists) {
        for (const unsigned ordinal : list.instance_ordinals) {
            if (only_behaviors != nullptr && !instance_has_behaviors(*only_behaviors, ordinal)) {
                continue;
            }
            const std::string child = "tessera_slot.child_" + std::to_string(ordinal);
            const unsigned loops = open_record_loop(writer, list, reverse);
            writer.line("if (" + child + " == nullptr) {");
            writer.indent += 1;
            writer.line("continue;");
            writer.indent -= 1;
            writer.line("}");
            if (forwards_context(ordinal)) {
                writer.line("tessera::appfw::mount_child(*" + child + ", mount_context_);");
            } else if (argument.empty()) {
                writer.line(child + "->" + std::string(method) + "();");
            } else {
                writer.line(child + "->" + std::string(method) + "(" + std::string(argument) +
                            ");");
            }
            close_loops(writer, loops);
        }
    }
}

void emit_item_instance_dispatch(CppWriter& writer, const DynamicPlan& plan,
                                 std::string_view argument,
                                 const std::vector<ComponentInstance>& instances) {
    for (const ListTemplate& list : plan.lists) {
        for (const unsigned ordinal : list.instance_ordinals) {
            if (!instance_has_behaviors(instances, ordinal)) {
                continue;
            }
            const std::string child = "tessera_slot.child_" + std::to_string(ordinal);
            const unsigned loops = open_record_loop(writer, list, false);
            writer.line("if (" + child + " != nullptr &&");
            writer.line("    tessera::ui::dispatch_behavior_accelerator_of(*" + child + ", " +
                        std::string(argument) + ")) {");
            writer.line("    return true;");
            writer.line("}");
            close_loops(writer, loops);
        }
    }
}

} // namespace tessera::compiler::codegen::internal
