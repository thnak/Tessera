// SPDX-License-Identifier: MIT

#include "core/emit_common.hpp"
#include "emit_collect_instances.hpp"
#include "emit_item_context.hpp"
#include "emit_props.hpp"
#include "hooks/context_handlers.hpp"
#include "hooks/emit_environment.hpp"
#include "plan/emit_dynamic_plan_query.hpp"

#include <algorithm>

namespace tessera::compiler::codegen::internal {
namespace {

std::string item_context_member(unsigned ordinal, const std::string& name) {
    return "item_context_" + std::to_string(ordinal) + "_" + name + "_";
}

} // namespace

void fill_item_contexts(const ir::IrModule& module, std::vector<ComponentInstance>& instances) {
    for (ComponentInstance& instance : instances) {
        if (!instance.in_template()) {
            continue;
        }
        const ir::Component* target = find_module_component(module, instance.component_id);
        if (target == nullptr) {
            continue;
        }
        for (const ir::Environment& env : target->environment) {
            if (env.provider.rfind("context:", 0) == 0) {
                instance.item_contexts.push_back({env.provider.substr(8),
                                                  "set_environment_" + env.name,
                                                  item_context_member(instance.ordinal, env.name),
                                                  environment_cpp_type(env, module.types)});
            }
        }
        std::vector<ComponentInstance> below;
        std::string error;
        (void)collect_component_instances(module, *target, below, error);
        for (const ForwardedContext& forwarded : forwarded_contexts(*target, module, below)) {
            instance.item_contexts.push_back(
                {forwarded.context, "set_forwarded_" + forwarded.context,
                 item_context_member(instance.ordinal, forwarded.context), forwarded.cpp_type});
        }
    }
}

void emit_item_context_members(CppWriter& writer, const std::vector<ComponentInstance>& instances) {
    const bool any = std::ranges::any_of(instances, [](const ComponentInstance& instance) {
        return !instance.item_contexts.empty();
    });
    if (!any) {
        return;
    }
    writer.line("// The context values handed to the per-item instances, for items built later.");
    for (const ComponentInstance& instance : instances) {
        for (const ItemContext& context : instance.item_contexts) {
            writer.line("std::optional<" + context.cpp_type + "> " + context.member + ";");
        }
    }
}

void emit_item_context_push(CppWriter& writer, const DynamicPlan& plan,
                            const ComponentInstance& instance, const std::string& setter,
                            const std::string& value) {
    const auto context =
        std::ranges::find_if(instance.item_contexts, [&](const ItemContext& candidate) {
            return candidate.setter == setter;
        });
    if (context == instance.item_contexts.end()) {
        return;
    }
    writer.line("this->" + context->member + " = " + value + ";");
    const std::string child = ".child_" + std::to_string(instance.ordinal);
    for (const ListTemplate& list : plan.lists) {
        if (std::ranges::find(list.instance_ordinals, instance.ordinal) ==
            list.instance_ordinals.end()) {
            continue;
        }
        const std::string table = item_table_prefix(list) + "_items_";
        std::string record = table + "[tessera_item]";
        if (list.outer_ordinal != 0) {
            const std::string outer = list.outer_table + "_items_";
            writer.open("for (auto& tessera_group : " + outer + ")");
            writer.open("for (auto& tessera_row : tessera_group.list_" +
                        std::to_string(list.ordinal) + "_items)");
            record = "tessera_row";
        } else {
            writer.open("for (std::size_t tessera_item = 0; tessera_item < " + table +
                        ".size(); ++tessera_item)");
        }
        writer.open("if (" + record + child + " != nullptr)");
        writer.line(record + child + "->" + setter + "(*this->" + context->member + ");");
        writer.close("");
        writer.close("");
        if (list.outer_ordinal != 0) {
            writer.close("");
        }
    }
}

} // namespace tessera::compiler::codegen::internal
