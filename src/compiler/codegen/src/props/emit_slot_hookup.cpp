// SPDX-License-Identifier: MIT

// The caller's half of a provider over a slot (issue #1170): after the callee is built, one sink
// per context sets the consumers inside the slot content, per-item ones included. Split out of
// emit_provider_push.cpp at its size budget.

#include "core/emit_common.hpp"
#include "emit_item_context.hpp"
#include "emit_props.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// Advances `ordinal` over `node`'s subtree exactly as collect_instances numbers it.
void count_subtree(const ir::Node& node, unsigned& ordinal) {
    ++ordinal;
    for (const ir::Node& child : node.children) {
        count_subtree(child, ordinal);
    }
    if (node.fallback) {
        count_subtree(*node.fallback, ordinal);
    }
    if (node.item_template) {
        count_subtree(*node.item_template, ordinal);
    }
}

// The slot-content half of a collected node walk: the caller-owned instances under `node`, in
// pre-order, each with the ordinal collect_instances gave it. A nested instance whose component
// also provides `context` over its own slot shadows this provider for everything inside it, so its
// children are not entered (the nearest provider wins).
void collect_slot_consumers(const ir::IrModule& module, const ir::Node& node,
                            const std::string& context, unsigned& ordinal,
                            std::vector<std::pair<unsigned, const ir::Component*>>& out) {
    const unsigned self = ++ordinal;
    bool shadows = false;
    if (node.kind == ir::NodeKind::Component) {
        const ir::Component* target = find_module_component(module, node.component);
        if (target != nullptr) {
            out.emplace_back(self, target);
            for (const SlotContext& nested : slot_contexts(*target, module)) {
                shadows = shadows || nested.context == context;
            }
        }
    }
    for (const ir::Node& child : node.children) {
        if (shadows) {
            count_subtree(child, ordinal);
        } else {
            collect_slot_consumers(module, child, context, ordinal, out);
        }
    }
    if (node.fallback) {
        collect_slot_consumers(module, *node.fallback, context, ordinal, out);
    }
    if (node.item_template) {
        collect_slot_consumers(module, *node.item_template, context, ordinal, out);
    }
}

} // namespace

bool emit_slot_context_hookup(CppWriter& writer, const ir::IrModule& module,
                              const ir::Node& instance_node, unsigned ordinal,
                              const ir::Component& target,
                              const std::vector<ComponentInstance>& instances,
                              const DynamicPlan* plan) {
    bool any = false;
    for (const SlotContext& context : slot_contexts(target, module)) {
        std::vector<std::pair<unsigned, const ir::Component*>> consumers;
        unsigned counter = ordinal;
        for (const ir::Node& child : instance_node.children) {
            collect_slot_consumers(module, child, context.context, counter, consumers);
        }
        // What each consumer takes: its own environment value, or (issue #1187 item 2) the value
        // an intermediate forwards to the consumers below it.
        CppWriter sets;
        sets.indent = writer.indent + 1;
        for (const auto& [consumer_ordinal, component] : consumers) {
            std::vector<std::string> setters;
            for (const ir::Environment& env : component->environment) {
                if (env.provider == "context:" + context.context) {
                    setters.push_back("set_environment_" + env.name);
                }
            }
            if (component_forwards(module, *component, context.context)) {
                setters.push_back("set_forwarded_" + context.context);
            }
            const ComponentInstance* item = nullptr;
            for (const ComponentInstance& instance : instances) {
                if (instance.ordinal == consumer_ordinal && instance.in_template()) {
                    item = &instance;
                }
            }
            for (const std::string& setter : setters) {
                if (item == nullptr) {
                    sets.line("this->" + instance_member(consumer_ordinal) + "." + setter +
                              "(value);");
                } else if (plan != nullptr) {
                    emit_item_context_push(sets, *plan, *item, setter, "value");
                }
            }
        }
        if (sets.text.empty()) {
            continue;
        }
        any = true;
        writer.line("// slot content of " + target.name + " reads context `" + context.context +
                    "`.");
        writer.line("this->" + instance_member(ordinal) + ".on_slot_context_" + context.context +
                    "([this](const " + context.cpp_type + "& value) {");
        writer.text += sets.text;
        writer.line("});");
    }
    return any;
}

} // namespace tessera::compiler::codegen::internal
