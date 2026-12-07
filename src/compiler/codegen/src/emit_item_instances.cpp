// SPDX-License-Identifier: MIT

// The per-item component instances of a list template: which owners have any, and the loops that
// forward a lifecycle, behavior or accelerator call to each live item's instance
// (docs/design/compiler-node-state.md section 3).

#include "emit_dynamic.hpp"
#include "emit_virtual.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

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
            return instance.behaviors;
        }
    }
    return false;
}

void emit_item_teardown(CppWriter& writer, const ListTemplate& list,
                        const std::vector<ComponentInstance>& instances) {
    // A removed key drops its record: unmount its component instances (cleanups) and leave the
    // owner's scheduler before the subtree dies (docs/design/compiler-node-state.md section 3).
    if (list.instance_ordinals.empty()) {
        return;
    }
    writer.open("for (std::size_t tessera_slot = 0; tessera_slot < tessera_old_count; "
                "++tessera_slot)");
    writer.open("if (tessera_reused[tessera_slot])");
    writer.line("continue;");
    writer.close("");
    for (const unsigned instance_ordinal : list.instance_ordinals) {
        const std::string field =
            "tessera_old_items[tessera_slot].child_" + std::to_string(instance_ordinal);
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
    writer.close("");
}

bool list_parks_rows(const ListTemplate& list) {
    return !list.is_virtual && !list_is_windowed(list);
}

void emit_item_revive(CppWriter& writer, const ListTemplate& list,
                      const std::vector<ComponentInstance>& instances, const std::string& item) {
    // A parked row was unmounted and left the scheduler; it rejoins as a newly built item does.
    for (const unsigned instance_ordinal : list.instance_ordinals) {
        const std::string field = item + ".child_" + std::to_string(instance_ordinal);
        bool services = false;
        for (const ComponentInstance& instance : instances) {
            if (instance.ordinal == instance_ordinal) {
                services = instance.services;
            }
        }
        writer.open("if (" + field + " != nullptr)");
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

void emit_item_park(CppWriter& writer, const ListTemplate& list) {
    const std::string ordinal = std::to_string(list.ordinal);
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
        const std::string table = item_table_prefix(list) + "_items_";
        for (const unsigned ordinal : list.instance_ordinals) {
            if (only_behaviors != nullptr && !instance_has_behaviors(*only_behaviors, ordinal)) {
                continue;
            }
            const std::string child = "tessera_slot.child_" + std::to_string(ordinal);
            if (reverse) {
                writer.open("for (std::size_t tessera_item = " + table +
                            ".size(); tessera_item-- > 0;)");
            } else {
                writer.open("for (std::size_t tessera_item = 0; tessera_item < " + table +
                            ".size(); ++tessera_item)");
            }
            writer.line("auto& tessera_slot = " + table + "[tessera_item];");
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
            writer.close("");
        }
    }
}

void emit_item_instance_dispatch(CppWriter& writer, const DynamicPlan& plan,
                                 std::string_view argument,
                                 const std::vector<ComponentInstance>& instances) {
    for (const ListTemplate& list : plan.lists) {
        const std::string table = item_table_prefix(list) + "_items_";
        for (const unsigned ordinal : list.instance_ordinals) {
            if (!instance_has_behaviors(instances, ordinal)) {
                continue;
            }
            const std::string child = "tessera_slot.child_" + std::to_string(ordinal);
            writer.open("for (std::size_t tessera_item = 0; tessera_item < " + table +
                        ".size(); ++tessera_item)");
            writer.line("auto& tessera_slot = " + table + "[tessera_item];");
            writer.line("if (" + child + " != nullptr &&");
            writer.line("    tessera::ui::dispatch_behavior_accelerator_of(*" + child + ", " +
                        std::string(argument) + ")) {");
            writer.line("    return true;");
            writer.line("}");
            writer.close("");
        }
    }
}

} // namespace tessera::compiler::codegen::internal
