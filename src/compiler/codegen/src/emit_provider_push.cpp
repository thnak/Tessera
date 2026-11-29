// SPDX-License-Identifier: MIT

// The provider push of the static context form (ADR-066 item 5, issue #802): the provider half of
// `apply_props()`. A component that renders `<Ctx.Provider value={e}>` evaluates `e` — a pure
// expression of its props and state — and pushes it into every instance below it whose component
// consumes `Ctx`, so the nearest provider wins without a runtime walk: the parent knows its
// children. A consumer under no provider keeps the `createContext` default its IR environment
// entry carries, which is what the field is initialized with.
//
// Slot content is the one place the parent does not know its children: a provider that wraps the
// component's own `{children}` slot (the router shim's `<Outlet context>`, issue #1170) reaches
// instances the *caller* owns. The provider therefore exposes a sink registry
// (`on_slot_context_<Ctx>`) and the caller, which does know the slot content, registers one sink
// per context that sets the consumers inside its slot content (emit_composition.cpp).

#include "emit_environment.hpp"
#include "emit_props.hpp"
#include "value_ops.hpp"

#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// The provider nodes of one component's tree, by context name. The nearest provider wins without a
// runtime walk: this map is what `apply_props()` pushes from, and a nested provider of the same
// context overwrites the outer one during the pre-order walk, which is the shadowing rule React's
// tree gives.
void collect_providers(const ir::Node& node, std::map<std::string, const ir::Node*>& out) {
    if (!node.provider.empty()) {
        out[node.provider] = &node;
    }
    for (const ir::Node& child : node.children) {
        collect_providers(child, out);
    }
    if (node.fallback) {
        collect_providers(*node.fallback, out);
    }
    if (node.item_template) {
        collect_providers(*node.item_template, out);
    }
}

bool subtree_has_slot(const ir::Node& node) {
    if (node.kind == ir::NodeKind::Slot) {
        return true;
    }
    for (const ir::Node& child : node.children) {
        if (subtree_has_slot(child)) {
            return true;
        }
    }
    return false;
}

std::string sinks_member(const std::string& context) {
    return "slot_context_" + context + "_sinks_";
}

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
                            const std::string& context, bool in_loop, unsigned& ordinal,
                            std::vector<std::pair<unsigned, const ir::Component*>>& out) {
    const unsigned self = ++ordinal;
    in_loop = in_loop || static_cast<bool>(node.loop);
    bool shadows = false;
    if (node.kind == ir::NodeKind::Component) {
        const ir::Component* target = find_module_component(module, node.component);
        if (target != nullptr) {
            if (!in_loop) {
                out.emplace_back(self, target);
            }
            for (const SlotContext& nested : slot_contexts(*target, module)) {
                shadows = shadows || nested.context == context;
            }
        }
    }
    for (const ir::Node& child : node.children) {
        if (shadows) {
            count_subtree(child, ordinal);
        } else {
            collect_slot_consumers(module, child, context, in_loop, ordinal, out);
        }
    }
    if (node.fallback) {
        collect_slot_consumers(module, *node.fallback, context, in_loop, ordinal, out);
    }
    if (node.item_template) {
        collect_slot_consumers(module, *node.item_template, context, true, ordinal, out);
    }
}

} // namespace

std::vector<SlotContext> slot_contexts(const ir::Component& owner, const ir::IrModule& module) {
    std::vector<SlotContext> found;
    std::map<std::string, const ir::Node*> provided;
    if (!collect_providers(owner, provided)) {
        return found;
    }
    for (const auto& [context, node] : provided) {
        if (node->provider_value == nullptr || !subtree_has_slot(*node)) {
            continue;
        }
        // The value's C++ type is the context's, which only a consumer's environment entry names.
        for (const ir::Component& candidate : module.components) {
            bool matched = false;
            for (const ir::Environment& env : candidate.environment) {
                if (env.provider == "context:" + context) {
                    found.push_back({context, node, environment_cpp_type(env, module.types),
                                     env.argument.kind == ir::ExprKind::Record});
                    matched = true;
                    break;
                }
            }
            if (matched) {
                break;
            }
        }
    }
    return found;
}

bool needs_apply_props(const ir::Component& owner,
                       const std::vector<ComponentInstance>& instances) {
    std::map<std::string, const ir::Node*> provided;
    if (collect_providers(owner, provided)) {
        return true;
    }
    for (const ComponentInstance& instance : instances) {
        if (!instance.props.empty()) {
            return true;
        }
    }
    return false;
}

void emit_slot_context_declarations(CppWriter& writer, const std::vector<SlotContext>& contexts) {
    for (const SlotContext& context : contexts) {
        const std::string sink = "std::function<void(const " + context.cpp_type + "&)>";
        writer.line("// Slot content owned by the caller reads `" + context.context +
                    "`: the caller registers a sink that moves its consumers (issue #1170).");
        writer.line("void on_slot_context_" + context.context + "(" + sink + " sink);");
        writer.line("std::vector<" + sink + "> " + sinks_member(context.context) + ";");
    }
}

bool emit_slot_context_definitions(CppWriter& writer, const ir::Component& owner,
                                   const std::vector<SlotContext>& contexts, std::string& error) {
    for (const SlotContext& context : contexts) {
        const ExprEmission value = emit_initializer_expr(*context.provider->provider_value, owner);
        if (!value.error.empty()) {
            error = "the value of provider `" + context.context + "`: " + value.error;
            return false;
        }
        const std::string sink = "std::function<void(const " + context.cpp_type + "&)>";
        writer.open("void " + owner.name + "::on_slot_context_" + context.context + "(" + sink +
                    " sink)");
        writer.line("const " + context.cpp_type + " value = " + value.text + ";");
        writer.line("sink(value);");
        writer.line(sinks_member(context.context) + ".push_back(std::move(sink));");
        writer.close("");
        writer.line("");
    }
    return true;
}

void emit_slot_context_pushes(CppWriter& writer, const ir::Component& owner,
                              const std::vector<SlotContext>& contexts, std::string& error) {
    for (const SlotContext& context : contexts) {
        const ExprEmission value = emit_initializer_expr(*context.provider->provider_value, owner);
        if (!value.error.empty()) {
            error = "the value of provider `" + context.context + "`: " + value.error;
            return;
        }
        writer.open("");
        writer.line("const " + context.cpp_type + " slot_value = " + value.text + ";");
        writer.line("for (const auto& sink : " + sinks_member(context.context) + ") {");
        writer.line("  sink(slot_value);");
        writer.line("}");
        writer.close("");
    }
}

bool emit_slot_context_hookup(CppWriter& writer, const ir::IrModule& module,
                              const ir::Node& instance_node, unsigned ordinal,
                              const ir::Component& target) {
    bool any = false;
    for (const SlotContext& context : slot_contexts(target, module)) {
        std::vector<std::pair<unsigned, const ir::Component*>> consumers;
        unsigned counter = ordinal;
        for (const ir::Node& child : instance_node.children) {
            collect_slot_consumers(module, child, context.context, false, counter, consumers);
        }
        std::vector<std::string> sets;
        for (const auto& [consumer_ordinal, component] : consumers) {
            for (const ir::Environment& env : component->environment) {
                if (env.provider == "context:" + context.context) {
                    sets.push_back("this->" + instance_member(consumer_ordinal) +
                                   ".set_environment_" + env.name + "(value);");
                }
            }
        }
        if (sets.empty()) {
            continue;
        }
        any = true;
        writer.line("// slot content of " + target.name + " reads context `" + context.context +
                    "`.");
        writer.line("this->" + instance_member(ordinal) + ".on_slot_context_" + context.context +
                    "([this](const " + context.cpp_type + "& value) {");
        ++writer.indent;
        for (const std::string& set : sets) {
            writer.line(set);
        }
        --writer.indent;
        writer.line("});");
    }
    return any;
}

bool collect_providers(const ir::Component& owner, std::map<std::string, const ir::Node*>& out) {
    collect_providers(owner.root, out);
    return !out.empty();
}

bool emit_provider_pushes(CppWriter& writer, const ir::Component& owner, const ir::IrModule& module,
                          const std::map<std::string, const ir::Node*>& provided,
                          const std::vector<ComponentInstance>& instances, std::string& error) {
    if (provided.empty()) {
        return true;
    }
    // The provider pushes first: a consumer's first frame reads the provided value, not the
    // default, before its own props move it.
    for (const ComponentInstance& instance : instances) {
        if (instance.in_template()) {
            // A per-item instance's context values follow its item's lifecycle; the item builder
            // would need the provider's locals, which this slice defers.
            continue;
        }
        const ir::Component* target = find_module_component(module, instance.component_id);
        if (target == nullptr) {
            continue;
        }
        for (const ir::Environment& env : target->environment) {
            if (env.provider.rfind("context:", 0) != 0) {
                continue;
            }
            const std::string context = env.provider.substr(8);
            const auto provided_node = provided.find(context);
            if (provided_node == provided.end() ||
                provided_node->second->provider_value == nullptr) {
                // No provider here: the consumer keeps the createContext default. A provider in a
                // *different* module is the walk's TESSERA_REACT_CONTEXT_DYNAMIC case.
                continue;
            }
            const ExprEmission value =
                emit_initializer_expr(*provided_node->second->provider_value, owner);
            if (!value.error.empty()) {
                error = "the value of provider `" + context + "`: " + value.error;
                return false;
            }
            writer.line("// context `" + context + "` -> " + instance.component_id +
                        " instance (pre-order index " + std::to_string(instance.ordinal) + ").");
            writer.line("this->" + instance_member(instance.ordinal) + ".set_environment_" +
                        env.name + "(" + value.text + ");");
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
