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
//
// A consumer reached only through an intermediate component's own children is not an instance the
// caller owns either (issue #1187 item 2). The intermediate therefore forwards: it exposes a
// `set_forwarded_<Ctx>` setter the caller's sink calls, stores the last value it received, and
// its own `apply_props()` re-delivers that value to the sinks its build registered for the
// instances below it — a direct leaf is set in the same pass, a further intermediate gets its
// own `set_forwarded_` call, one hop per level. The nearest provider still wins because delivery
// stops at a component that provides the context over its own slot (see `subtree_consumes`).

#include "core/emit_common.hpp"
#include "emit_collect_instances.hpp"
#include "emit_item_context.hpp"
#include "emit_props.hpp"
#include "expr/emit_expr.hpp"
#include "hooks/context_handlers.hpp"
#include "hooks/emit_environment.hpp"

#include <algorithm>
#include <map>
#include <optional>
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

// True when `target` sits inside a list template under `node`: its value may read the loop's
// locals.
bool inside_loop(const ir::Node& node, const ir::Node* target, bool looped) {
    looped = looped || static_cast<bool>(node.loop);
    if (&node == target) {
        return looped;
    }
    const auto below = [&](const ir::Node& child) { return inside_loop(child, target, looped); };
    return std::ranges::any_of(node.children, below) || (node.fallback && below(*node.fallback)) ||
           (node.item_template && inside_loop(*node.item_template, target, true));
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

// True when `component`'s own tree holds a consumer of `context` that no nearer slot provider
// of the same context shadows, and the component does not itself provide `context` over a slot
// (that component is the provider for its subtree, never a forwarder). The walk mirrors
// `collect_slot_consumers` without the ordinal bookkeeping.
bool subtree_consumes(const ir::IrModule& module, const ir::Node& node, const std::string& context,
                      unsigned depth) {
    if (depth > 64) {
        return false; // a reference cycle is rejected elsewhere; keep this walk finite
    }
    if (node.kind == ir::NodeKind::Component) {
        const ir::Component* target = find_module_component(module, node.component);
        if (target != nullptr) {
            for (const ir::Environment& env : target->environment) {
                if (env.provider == "context:" + context) {
                    return true;
                }
            }
            bool shadows = false;
            for (const SlotContext& nested : slot_contexts(*target, module)) {
                shadows = shadows || nested.context == context;
            }
            if (!shadows && subtree_consumes(module, target->root, context, depth + 1)) {
                return true;
            }
        }
    }
    for (const ir::Node& child : node.children) {
        if (subtree_consumes(module, child, context, depth)) {
            return true;
        }
    }
    if (node.fallback && subtree_consumes(module, *node.fallback, context, depth)) {
        return true;
    }
    return node.item_template && subtree_consumes(module, *node.item_template, context, depth);
}

} // namespace

// True when an instance of the component named by `component_id` carries an unshadowed consumer
// of `context` — itself (a direct consumer) or below it — so a value pushed into the instance
// must be re-delivered onwards. A component that provides `context` over its own slot is its
// subtree's provider, never a transit.
bool instance_transits(const ir::IrModule& module, const std::string& component_id,
                       const std::string& context) {
    const ir::Component* target = find_module_component(module, component_id);
    if (target == nullptr) {
        return false;
    }
    for (const ir::Environment& env : target->environment) {
        if (env.provider == "context:" + context) {
            return true;
        }
    }
    for (const SlotContext& nested : slot_contexts(*target, module)) {
        if (nested.context == context) {
            return false;
        }
    }
    return subtree_consumes(module, target->root, context, 0);
}

// The instances `owner` owns, collected on demand: the forward hookup runs in a caller's
// composition walk, where only the module is at hand.
std::vector<ComponentInstance> instances_of(const ir::IrModule& module,
                                            const ir::Component& owner) {
    std::vector<ComponentInstance> instances;
    std::string error;
    (void)collect_component_instances(module, owner, instances, error);
    return instances;
}

// True when `component` exposes `set_forwarded_<context>` — it forwards the context (issue
// #1187 item 2) instead of consuming it itself.
bool component_forwards(const ir::IrModule& module, const ir::Component& component,
                        const std::string& context) {
    for (const ForwardedContext& forwarded :
         forwarded_contexts(component, module, instances_of(module, component))) {
        if (forwarded.context == context) {
            return true;
        }
    }
    return false;
}

// The contexts `owner` forwards to consumers below its instances: every context some component
// in `module` consumes, transiting one of `owner`'s instances, where `owner` neither consumes
// nor provides that context over its slot itself. A context is forwarded at most once per
// owner, and every instance of such a transit forwards its own copy of the value.
std::vector<ForwardedContext> forwarded_contexts(const ir::Component& owner,
                                                 const ir::IrModule& module,
                                                 const std::vector<ComponentInstance>& instances) {
    std::vector<ForwardedContext> found;
    for (const ir::Component& candidate : module.components) {
        for (const ir::Environment& env : candidate.environment) {
            if (env.provider.rfind("context:", 0) != 0) {
                continue;
            }
            const std::string context = env.provider.substr(8);
            bool known = false;
            for (const ForwardedContext& existing : found) {
                known = known || existing.context == context;
            }
            if (known) {
                continue;
            }
            bool own = false;
            for (const ir::Environment& mine : owner.environment) {
                own = own || mine.provider == "context:" + context;
            }
            for (const SlotContext& mine : slot_contexts(owner, module)) {
                own = own || mine.context == context;
            }
            if (own) {
                continue;
            }
            bool transits = false;
            for (const ComponentInstance& instance : instances) {
                if (instance_transits(module, instance.component_id, context)) {
                    transits = true;
                    break;
                }
            }
            if (transits) {
                found.push_back({context, environment_cpp_type(env, module.types)});
            }
        }
    }
    return found;
}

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
                                     env.argument.kind == ir::ExprKind::Record ||
                                         env_has_context_handlers(env, module.types)});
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

bool needs_apply_props(const ir::Component& owner, const std::vector<ComponentInstance>& instances,
                       const ir::IrModule& module) {
    std::map<std::string, const ir::Node*> provided;
    if (collect_providers(owner, provided)) {
        return true;
    }
    // Issue #1187 item 2: a forwarded context re-delivers its value in `apply_props()`, so a
    // component that forwards (and neither provides nor takes props below) still needs the pass.
    if (!forwarded_contexts(owner, module, instances).empty()) {
        return true;
    }
    for (const ComponentInstance& instance : instances) {
        if (!instance.props.empty()) {
            return true;
        }
    }
    return false;
}

void emit_slot_context_declarations(CppWriter& writer, const std::vector<SlotContext>& contexts,
                                    const std::vector<ForwardedContext>& forwarded) {
    for (const SlotContext& context : contexts) {
        const std::string sink = "std::function<void(const " + context.cpp_type + "&)>";
        writer.line("// Slot content owned by the caller reads `" + context.context +
                    "`: the caller registers a sink that moves its consumers (issue #1170).");
        writer.line("void on_slot_context_" + context.context + "(" + sink + " sink);");
        writer.line("std::vector<" + sink + "> " + sinks_member(context.context) + ";");
    }
    emit_forwarded_declarations(writer, forwarded);
}
bool emit_slot_context_definitions(CppWriter& writer, const ir::Component& owner,
                                   const ir::IrModule& module,
                                   const std::vector<SlotContext>& contexts, std::string& error) {
    const std::vector<ContextHandlerInfo> infos = module_context_handler_infos(module);
    for (const SlotContext& context : contexts) {
        const ContextHandlerInfo* info = find_context_handler_info(infos, context.context);
        const std::string sink = "std::function<void(const " + context.cpp_type + "&)>";
        writer.open("void " + owner.name + "::on_slot_context_" + context.context + "(" + sink +
                    " sink)");
        if (info != nullptr) {
            if (!emit_context_carrier_value(writer, owner, module, *info, *context.provider,
                                            "value", error)) {
                return false;
            }
        } else {
            const ExprEmission value =
                emit_initializer_expr(*context.provider->provider_value, owner);
            if (!value.error.empty()) {
                error = "the value of provider `" + context.context + "`: " + value.error;
                return false;
            }
            writer.line("const " + context.cpp_type + " value = " + value.text + ";");
        }
        writer.line("sink(value);");
        writer.line(sinks_member(context.context) + ".push_back(std::move(sink));");
        writer.close("");
        writer.line("");
    }
    return true;
}

void emit_slot_context_pushes(CppWriter& writer, const ir::Component& owner,
                              const ir::IrModule& module, const std::vector<SlotContext>& contexts,
                              std::string& error) {
    const std::vector<ContextHandlerInfo> infos = module_context_handler_infos(module);
    for (const SlotContext& context : contexts) {
        const ContextHandlerInfo* info = find_context_handler_info(infos, context.context);
        writer.open("");
        if (info != nullptr) {
            if (!emit_context_carrier_value(writer, owner, module, *info, *context.provider,
                                            "slot_value", error)) {
                return;
            }
        } else {
            const ExprEmission value =
                emit_initializer_expr(*context.provider->provider_value, owner);
            if (!value.error.empty()) {
                error = "the value of provider `" + context.context + "`: " + value.error;
                return;
            }
            writer.line("const " + context.cpp_type + " slot_value = " + value.text + ";");
        }
        writer.line("for (const auto& sink : " + sinks_member(context.context) + ") {");
        writer.line("  sink(slot_value);");
        writer.line("}");
        writer.close("");
    }
}

bool collect_providers(const ir::Component& owner, std::map<std::string, const ir::Node*>& out) {
    collect_providers(owner.root, out);
    return !out.empty();
}

bool emit_provider_pushes(CppWriter& writer, const ir::Component& owner, const ir::IrModule& module,
                          const std::map<std::string, const ir::Node*>& provided,
                          const std::vector<ComponentInstance>& instances, const DynamicPlan& plan,
                          std::string& error) {
    if (provided.empty()) {
        return true;
    }
    // The provider pushes first: a consumer's first frame reads the provided value, not the
    // default, before its own props move it.
    for (const ComponentInstance& instance : instances) {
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
            // A provider inside a list template reads loop locals the owner does not have here.
            if (instance.in_template() && inside_loop(owner.root, provided_node->second, false)) {
                continue;
            }
            const auto deliver = [&](const std::string& value) {
                const std::string setter = "set_environment_" + env.name;
                if (instance.in_template()) {
                    emit_item_context_push(writer, plan, instance, setter, value);
                } else {
                    writer.line("this->" + instance_member(instance.ordinal) + "." + setter + "(" +
                                value + ");");
                }
            };
            writer.line("// context `" + context + "` -> " + instance.component_id +
                        " instance (pre-order index " + std::to_string(instance.ordinal) + ").");
            const std::optional<ContextHandlerInfo> handler_info =
                context_handler_info_for_env(env, module.types);
            if (handler_info) {
                const std::string variable =
                    "context_value_" + std::to_string(instance.ordinal) + "_" + env.name;
                if (!emit_context_carrier_value(writer, owner, module, *handler_info,
                                                *provided_node->second, variable, error)) {
                    return false;
                }
                deliver(variable);
                continue;
            }
            const ExprEmission value =
                emit_initializer_expr(*provided_node->second->provider_value, owner);
            if (!value.error.empty()) {
                error = "the value of provider `" + context + "`: " + value.error;
                return false;
            }
            deliver(value.text);
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
