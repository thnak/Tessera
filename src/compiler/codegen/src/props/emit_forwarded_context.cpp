// SPDX-License-Identifier: MIT
//
// The forwarded-context emission of the static context form (issue #1187 item 2): an
// intermediate component that carries a context value to a consumer below its own instances
// exposes `set_forwarded_<Ctx>`, stores the last value it received, and re-delivers it from
// its `apply_props()` to the sinks its build registered for the instances below. Detection
// (`forwarded_contexts`, `instance_transits`) stays with the provider push in
// emit_provider_push.cpp; this file is the emission half, split out at the 500-line hard
// limit. The nearest provider still wins: delivery stops at a component that provides the
// context over its own slot.

#include "core/emit_common.hpp"
#include "emit_collect_instances.hpp"
#include "emit_item_context.hpp"
#include "emit_props.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

std::string sinks_member(const std::string& context) {
    return "slot_context_" + context + "_sinks_";
}

// The last forwarded value of `context` and whether one arrived (issue #1187 item 2).
std::string forwarded_value_member(const std::string& context) {
    return "forwarded_value_" + context + "_";
}

std::string forwarded_ready_member(const std::string& context) {
    return "forwarded_value_" + context + "_ready_";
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

} // namespace

void emit_forwarded_declarations(CppWriter& writer,
                                 const std::vector<ForwardedContext>& forwarded) {
    for (const ForwardedContext& context : forwarded) {
        const std::string sink = "std::function<void(const " + context.cpp_type + "&)>";
        writer.line("// A consumer below an instance reads `" + context.context +
                    "` through this component (issue #1187): the caller's sink calls this "
                    "setter, which moves the consumers below.");
        writer.line("void set_forwarded_" + context.context + "(const " + context.cpp_type +
                    "& value);");
        writer.line("void on_slot_context_" + context.context + "(" + sink + " sink);");
        writer.line(context.cpp_type + " " + forwarded_value_member(context.context) + ";");
        writer.line("bool " + forwarded_ready_member(context.context) + " = false;");
        writer.line("std::vector<" + sink + "> " + sinks_member(context.context) + ";");
    }
}

bool emit_forwarded_context_definitions(CppWriter& writer, const ir::Component& owner,
                                        const std::vector<ForwardedContext>& forwarded) {
    for (const ForwardedContext& context : forwarded) {
        const std::string sink = "std::function<void(const " + context.cpp_type + "&)>";
        writer.open("void " + owner.name + "::set_forwarded_" + context.context + "(const " +
                    context.cpp_type + "& value)");
        writer.line("// The value arrives from the providing ancestor; this component only "
                    "forwards it to the consumers below (issue #1187).");
        writer.line(forwarded_value_member(context.context) + " = value;");
        writer.line(forwarded_ready_member(context.context) + " = true;");
        // Schedule the re-delivery: apply_props() runs from apply_state() on a scheduled
        // update and moves the sinks below (and any direct leaf). No synchronous hop: a sink
        // registered on this component may set this component again (the Shell hookup), which
        // would recurse (issue #1187).
        // Held while detached: the value usually arrives during build().
        writer.line("update_ticket_.schedule_or_hold();");
        writer.close("");
        writer.line("");
        writer.open("void " + owner.name + "::on_slot_context_" + context.context + "(" + sink +
                    " sink)");
        writer.line("// A sink below this component: deliver the last forwarded value now, "
                    "then on every apply_props() (issue #1187).");
        writer.open("if (" + forwarded_ready_member(context.context) + ")");
        writer.line("sink(" + forwarded_value_member(context.context) + ");");
        writer.close("");
        writer.line(sinks_member(context.context) + ".push_back(std::move(sink));");
        writer.close("");
        writer.line("");
    }
    return true;
}

void emit_forwarded_context_pushes(CppWriter& writer, const ir::Component& owner,
                                   const ir::IrModule& module,
                                   const std::vector<ComponentInstance>& instances,
                                   const DynamicPlan& plan,
                                   const std::vector<ForwardedContext>& forwarded) {
    (void)owner; // the instances already name the owner's consumers
    for (const ForwardedContext& context : forwarded) {
        writer.open("if (" + forwarded_ready_member(context.context) + ")");
        writer.line("// Forwarded context `" + context.context +
                    "`: re-deliver the value this component received (issue #1187).");
        writer.line("for (const auto& sink : " + sinks_member(context.context) + ") {");
        writer.line("  sink(" + forwarded_value_member(context.context) + ");");
        writer.line("}");
        // A direct consumer below needs no sink: set it here, in the same pass.
        for (const ComponentInstance& instance : instances) {
            if (instance.in_template()) {
                // Per-item instances: a consumer and a further intermediate alike.
                for (const ItemContext& item : instance.item_contexts) {
                    if (item.context == context.context) {
                        emit_item_context_push(writer, plan, instance, item.setter,
                                               forwarded_value_member(context.context));
                    }
                }
                continue;
            }
            const ir::Component* below_target =
                find_module_component(module, instance.component_id);
            if (below_target == nullptr) {
                continue;
            }
            for (const ir::Environment& env : below_target->environment) {
                if (env.provider == "context:" + context.context) {
                    writer.line("this->" + instance_member(instance.ordinal) + ".set_environment_" +
                                env.name + "(" + forwarded_value_member(context.context) + ");");
                }
            }
        }
        writer.close("");
    }
}

// The intermediate's half of the forward (issue #1187 item 2): in the owner's `build()`, after
// the instance `ordinal` (a further intermediate below the owner) is built, register into the
// owner's own `on_slot_context_<Ctx>` registry a sink that sets that instance from the owner's
// stored forwarded value. The owner's `apply_props()` re-delivery drives it; a direct leaf
// consumer needs no registration (the forwarded push in `apply_props()` sets it).
bool emit_forward_hookup(CppWriter& writer, const ir::IrModule& module, unsigned ordinal,
                         const ir::Component& target, const ir::Component& owner,
                         const std::vector<ComponentInstance>& owner_instances) {
    bool any = false;
    for (const ForwardedContext& forwarded : forwarded_contexts(owner, module, owner_instances)) {
        // Only an owner that is itself pushed into (some component instantiates it as a transit)
        // has a stored value worth re-delivering; a root caller forwarding to sibling route
        // instances would poison them with its never-set default (issue #1187).
        bool pushed_into = false;
        for (const ir::Component& candidate : module.components) {
            for (const ComponentInstance& instance : instances_of(module, candidate)) {
                if (instance.component_id == owner.id &&
                    instance_transits(module, instance.component_id, forwarded.context)) {
                    pushed_into = true;
                }
            }
        }
        if (!pushed_into) {
            continue;
        }
        if (!component_forwards(module, target, forwarded.context)) {
            continue;
        }
        std::vector<std::string> sets;
        sets.push_back("this->" + instance_member(ordinal) + ".set_forwarded_" + forwarded.context +
                       "(forwarded_value_" + forwarded.context + "_);");
        if (sets.empty()) {
            continue;
        }
        any = true;
        writer.line("// the intermediate below reads forwarded context `" + forwarded.context +
                    "` through " + owner.name + " (issue #1187).");
        writer.line("this->on_slot_context_" + forwarded.context + "([this](const " +
                    forwarded.cpp_type + "&) {");
        ++writer.indent;
        for (const std::string& set : sets) {
            writer.line(set);
        }
        --writer.indent;
        writer.line("});");
    }
    return any;
}

} // namespace tessera::compiler::codegen::internal
