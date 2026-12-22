// SPDX-License-Identifier: MIT

#include "core/emit_common.hpp"
#include "emit_behavior_options.hpp"
#include "emit_behavior_outputs.hpp"
#include "emit_behavior_providers.hpp"
#include "emit_behaviors.hpp"
#include "emit_focus.hpp"
#include "emit_item_instances.hpp"
#include "emit_transition.hpp"
#include "expr/emit_expr.hpp"
#include "plan/media_sites.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

std::string deferred_member(const ir::Behavior& behavior) {
    return member_name(behavior.id) + "deferred_";
}

// The C++ type a deferred value stores, or empty when the IR type has none (a record or a list).
std::string deferred_cpp_type(const ir::Behavior& behavior) {
    if (behavior.outputs.empty()) {
        return {};
    }
    const std::optional<std::string> type = cpp_type(behavior.outputs.front().type);
    return type ? *type : std::string();
}

bool emit_deferred_accessor(CppWriter& writer, const ir::Component& component,
                            const ir::Behavior& behavior, std::string& error) {
    const std::string type = deferred_cpp_type(behavior);
    if (type.empty() || behavior.args.empty() || behavior.outputs.empty()) {
        error = "behavior `" + behavior.id + "` is not a scalar deferred value";
        return false;
    }
    const ExprEmission current = emit_expr(behavior.args.front().expr, component);
    if (!current.error.empty()) {
        error = "behavior `" + behavior.id + "` value: " + current.error;
        return false;
    }
    // `useDeferredValue` alone is never pending (pending-ui-v1.md decision 4): the lane is the
    // component's own transition mark, so without one the value is its argument.
    const std::string held =
        has_transition_surface(component) ? "pending_transition_.pending()" : "false";
    writer.line("[[nodiscard]] " +
                std::string(type == "std::string" ? "const std::string&" : type) + " " +
                member_name(behavior.id) + behavior.outputs.front().name + "() const {");
    writer.line("    return " + member_name(behavior.id) + "deferred_.read(" + current.text + ", " +
                held + ");");
    writer.line("}");
    return true;
}

} // namespace

std::vector<std::string> deferred_accessor_calls(const ir::Component& component) {
    std::vector<std::string> calls;
    for (const ir::Behavior& behavior : component.behaviors) {
        if (behavior.behavior == "deferred_value" && !behavior.outputs.empty()) {
            calls.push_back(member_name(behavior.id) + behavior.outputs.front().name + "()");
        }
    }
    return calls;
}

bool node_instances_use_behaviors(const ir::IrModule& module, const ir::Node& node,
                                  unsigned depth) {
    if (node.kind == ir::NodeKind::Component) {
        const ir::Component* target = find_module_component(module, node.component);
        // A reference cycle is rejected elsewhere; the depth bound only keeps this walk finite.
        if (target != nullptr && depth < 64 &&
            (has_own_instances(*target) ||
             node_instances_use_behaviors(module, target->root, depth + 1))) {
            return true;
        }
    }
    for (const ir::Node& child : node.children) {
        if (node_instances_use_behaviors(module, child, depth)) {
            return true;
        }
    }
    if (node.fallback && node_instances_use_behaviors(module, *node.fallback, depth)) {
        return true;
    }
    return node.item_template && node_instances_use_behaviors(module, *node.item_template, depth);
}

bool has_behavior_seam(const ir::Component& component,
                       const std::vector<ComponentInstance>& instances) {
    if (has_own_instances(component) || component_uses_focus_actions(component)) {
        return true;
    }
    return std::any_of(instances.begin(), instances.end(), [](const ComponentInstance& instance) {
        return instance.behaviors || instance.focus;
    });
}

std::string behavior_member(const ir::Behavior& behavior) {
    return member_name(behavior.id);
}

bool uses_behaviors(const ir::Component& component) {
    for (const ir::Behavior& behavior : component.behaviors) {
        if (!model_backed_behavior(behavior)) {
            return true;
        }
    }
    return false;
}

bool emit_behavior_fields(CppWriter& writer, const ir::Component& component, std::string& error) {
    // A `useDeferredValue` keeps one settled scalar (pending-ui-v1.md section 6); a
    // `useTransition` keeps nothing, it reads the component's `TransitionMark`.
    for (const ir::Behavior& behavior : component.behaviors) {
        if (behavior.behavior != "deferred_value") {
            continue;
        }
        const std::string type = deferred_cpp_type(behavior);
        if (type.empty()) {
            error = "behavior `" + behavior.id + "` defers a value with no scalar C++ type";
            return false;
        }
        writer.line("// `" + behavior.id + "` (useDeferredValue): the last settled value.");
        writer.line("mutable tessera::ui::pending::DeferredScalar<" + type + "> " +
                    deferred_member(behavior) + ";");
    }
    if (!uses_behaviors(component)) {
        return true;
    }
    writer.line(
        "// ADR-064 item 7: the behavior instances. Each is attached after its target node");
    writer.line("// exists, updated when its hashed value options change, and detached in reverse");
    writer.line("// order at unmount. The rules live in the engine, not here.");
    for (const ir::Behavior& behavior : component.behaviors) {
        if (model_backed_behavior(behavior)) {
            continue; // read from the component's pending model, see the accessors
        }
        const std::string member = behavior_member(behavior);
        // The slot is the shared `Instance`, not the engine `Behavior`: the instance owns the
        // options hash and the attach/update/refresh/detach rules, so the generated base and the
        // preview session drive a behavior the same way (behavior-hooks-v1.md section 9).
        writer.line("tessera::ui::behavior::Instance " + member + ";");
        // The evaluated options, kept so `refresh_behaviors()` can recompute the outputs from the
        // scene's interaction state without re-evaluating an expression (behavior-hooks-v1.md
        // section 8: `refresh` does not consult the options hash).
        writer.line("std::vector<tessera::ui::behavior::ArgValue> args_" + member + ";");
    }
    return true;
}

bool claim_behavior_names(const ir::Component& component, std::set<std::string>& names,
                          std::string& error) {
    for (const ir::Behavior& behavior : component.behaviors) {
        const std::string member = behavior_member(behavior);
        if (behavior.behavior == "deferred_value" &&
            !names.insert(deferred_member(behavior)).second) {
            error = "behavior `" + behavior.id + "` collides with another generated member";
            return false;
        }
        if (!names.insert(member).second) {
            error = "behavior `" + behavior.id + "` collides with another generated member";
            return false;
        }
        // One accessor per output, named `<behavior>_<output>`, so a lowered `press.pressed` reads
        // a generated accessor rather than reaching into the instance.
        for (const ir::BehaviorOutput& output : behavior.outputs) {
            const std::string accessor = member + output.name;
            if (!names.insert(accessor).second) {
                error = "behavior output `" + behavior.id + "." + output.name +
                        "` collides with another generated member";
                return false;
            }
        }
    }
    return true;
}

bool emit_behavior_accessors(CppWriter& writer, const ir::Component& component,
                             std::string& error) {
    if (component.behaviors.empty()) {
        return true;
    }
    writer.line("// The behavior outputs, read by the expressions that reference them. Before the");
    writer.line("// first attach and after detach each holds its manifest default.");
    for (const ir::Behavior& behavior : component.behaviors) {
        const std::string member = behavior_member(behavior);
        if (behavior.behavior == "transition") {
            // pending-ui-v1.md section 5: `isPending` is the component's own transition mark.
            writer.line("[[nodiscard]] bool " + member + "isPending() const {");
            writer.line("    return pending_transition_.pending();");
            writer.line("}");
            continue;
        }
        if (behavior.behavior == "deferred_value") {
            if (!emit_deferred_accessor(writer, component, behavior, error)) {
                return false;
            }
            continue;
        }
        for (std::size_t index = 0; index < behavior.outputs.size(); ++index) {
            const ir::BehaviorOutput& output = behavior.outputs[index];
            const bool is_bool = output.type == "bool";
            const bool is_number = output.type == "number" || ir::is_floating_type(output.type) ||
                                   output.type == "int";
            const std::string type = is_bool ? "bool" : is_number ? "double" : "std::string_view";
            const std::string zero = is_bool ? "false" : is_number ? "0.0" : "{}";
            const std::string kind = is_bool ? "Bool" : is_number ? "Number" : "String";
            const std::string field = is_bool ? "boolean" : is_number ? "number" : "text";
            const std::string at = std::to_string(index);
            writer.line("[[nodiscard]] " + type + " " + member + output.name + "() const {");
            writer.line("    const auto outputs = " + member + ".outputs();");
            writer.line("    if (outputs.size() <= " + at + " || outputs[" + at +
                        "].kind != tessera::ui::behavior::OutputValue::Kind::" + kind + ") {");
            writer.line("        return " + zero + ";");
            writer.line("    }");
            writer.line("    return outputs[" + at + "]." + field + ";");
            writer.line("}");
        }
    }
    return true;
}

bool has_behavior_callbacks(const ir::Component& component) {
    return !callback_slots(component).empty();
}

bool has_behavior_dispatch(const ir::Component& component,
                           const std::vector<ComponentInstance>& instances) {
    return has_behavior_callbacks(component) ||
           std::any_of(instances.begin(), instances.end(),
                       [](const ComponentInstance& instance) { return instance.behaviors; });
}

bool emit_behavior_wiring(CppWriter& writer, const ir::Component& component,
                          const std::vector<const ir::Binding*>& bindings,
                          const std::vector<ComponentInstance>& instances, const DynamicPlan& plan,
                          std::string& error) {
    if (!has_behavior_seam(component, instances)) {
        return true;
    }
    const bool own = uses_behaviors(component);
    const bool own_focus = component_uses_focus_actions(component);
    const std::vector<MediaSite> media = collect_media_sites(component.root);
    bool item_behaviors = false;
    // Static instances forward in declaration order; per-item instances through the item tables.
    // A focus-only instance joins the same lists: attach_behaviors lends it the FocusManager.
    std::vector<const ComponentInstance*> forwarded;
    for (const ComponentInstance& instance : instances) {
        if (!instance.behaviors && !instance.focus) {
            continue;
        }
        if (instance.in_template()) {
            item_behaviors = true;
        } else {
            forwarded.push_back(&instance);
        }
    }
    const std::vector<CallbackSlot> callbacks = callback_slots(component);
    // The attach pass. Every target ref must hold a node before the behavior attaches, which is the
    // spec's rule (section 8, "conditional target"): a behavior is never half-attached, and a
    // target that did not resolve (a conditional branch that did not take, an empty list) leaves
    // the behavior detached rather than attached to nothing.
    writer.open("void " + component.name + "::attach_behaviors(tessera::ui::InputRouter& router)");
    if (own_focus) {
        // `ref.focus()` / `focusFirst()` act through the router's FocusManager: attach is the
        // one owner-driven moment that knows it, so lend it here (and clear it at detach).
        writer.line("focus_manager_ = &router.focus_manager();");
    }
    if (own || !media.empty()) {
        writer.line("const tessera::ui::behavior::Services services = "
                    "tessera::ui::behavior::make_services(router);");
    }
    for (const ir::Behavior& behavior : component.behaviors) {
        if (model_backed_behavior(behavior)) {
            continue;
        }
        const BehaviorProvider* provider = find_behavior_provider(behavior.behavior);
        if (provider == nullptr) {
            error = "TESSERA_BEHAVIOR_UNKNOWN: behavior `" + behavior.id + "` names `" +
                    behavior.behavior + "`, which is not an engine behavior";
            return false;
        }
        const std::string factory = "&" + std::string(provider->factory);
        const std::string member = behavior_member(behavior);
        // A behavior with no target (`useHotkeys`) has no node to wait for: it attaches at once,
        // which `Instance::attach` refuses on purpose for a behavior that declared targets and got
        // none.
        const bool targetless = behavior.targets.empty();
        // The target nodes, in manifest order. A ref member is a `Node*` the build pass assigned.
        std::string nodes = "const std::array<tessera::ui::Node*, " +
                            std::to_string(behavior.targets.size()) + "> targets_" + member + "{";
        for (std::size_t index = 0; index < behavior.targets.size(); ++index) {
            if (index != 0) {
                nodes += ", ";
            }
            nodes += member_name(behavior.targets[index]);
        }
        nodes += "}";
        if (!targetless) {
            writer.line(nodes + ";");
        }
        // The evaluated value options, in manifest order, into the member `refresh` reuses. A
        // callback arg carries its handler id; a value arg is evaluated here and again by
        // `update_behavior_options` when the state it reads changes.
        if (!emit_behavior_arg_evaluation(writer, component, behavior, callbacks, error)) {
            return false;
        }
        if (targetless) {
            writer.line("this->" + member + ".attach_untargeted(" + factory +
                        ", services, tessera::ui::behavior::ArgsView{args_" + member + "});");
            continue;
        }
        writer.line("this->" + member + ".attach(" + factory +
                    ", tessera::ui::behavior::Targets{targets_" + member +
                    "}, services, tessera::ui::behavior::ArgsView{args_" + member + "});");
    }
    for (const MediaSite& site : media) {
        writer.line("this->" + media_member(site.ordinal) + ".attach(services);");
    }
    for (const ComponentInstance* instance : forwarded) {
        writer.line(instance_member(instance->ordinal) + ".attach_behaviors(router);");
    }
    if (item_behaviors) {
        writer.line("behavior_router_ = &router;");
        emit_item_instance_calls(writer, plan, "attach_behaviors", "router", false, &instances);
    }
    writer.close("");
    writer.line("");
    // A refresh or a tick that moved an output marks the component dirty and schedules an update
    // (a no-op while detached): without it a class bound to `press.pressed` would not repaint on
    // dispatch, and a size read after layout (`useElementSize`) would never reach the screen.
    std::vector<std::string> output_reads;
    for (const ir::Behavior& behavior : component.behaviors) {
        if (model_backed_behavior(behavior)) {
            continue;
        }
        for (const ir::BehaviorOutput& output : behavior.outputs) {
            output_reads.push_back("this->" + behavior_member(behavior) + output.name + "()");
        }
    }
    // Scene-driven refresh (behavior-hooks-v1.md section 8): recompute outputs, skip the hash.
    writer.open("void " + component.name + "::refresh_behaviors()");
    emit_output_hash(writer, output_reads, "outputs_before");
    for (const ir::Behavior& behavior : component.behaviors) {
        if (model_backed_behavior(behavior)) {
            continue;
        }
        const std::string member = behavior_member(behavior);
        writer.line("if (this->" + member + ".attached()) {");
        ++writer.indent;
        writer.line("this->" + member + ".refresh(tessera::ui::behavior::ArgsView{args_" + member +
                    "});");
        --writer.indent;
        writer.line("}");
    }
    emit_output_change_check(writer, output_reads);
    for (const ComponentInstance* instance : forwarded) {
        writer.line(instance_member(instance->ordinal) + ".refresh_behaviors();");
    }
    if (item_behaviors) {
        emit_item_instance_calls(writer, plan, "refresh_behaviors", {}, false, &instances);
    }
    writer.close("");
    writer.line("");
    if (has_behavior_dispatch(component, instances)) {
        // The accelerator seam: the owner passes `InputDispatchResult::accelerator_fired` after a
        // dispatch, the behavior maps the binding to a handler id, and the base runs the handler
        // here, on the UI thread inside the dispatch (a behavior never invokes a callback).
        writer.open("bool " + component.name +
                    "::dispatch_behavior_accelerator(std::uint32_t fired)");
        const bool nested = !forwarded.empty() || item_behaviors;
        if (!callbacks.empty()) {
            writer.line("std::uint32_t handler = 0;");
            writer.line("tessera::ui::behavior::CallbackPayload payload;");
            writer.line("(void)payload;");
        }
        for (const ir::Behavior& behavior : component.behaviors) {
            if (callbacks.empty()) {
                break;
            }
            if (model_backed_behavior(behavior)) {
                continue;
            }
            const bool has_callback =
                std::any_of(behavior.args.begin(), behavior.args.end(),
                            [](const ir::BehaviorArg& arg) { return !arg.handler.empty(); });
            if (!has_callback) {
                continue;
            }
            writer.line("if (handler == 0) {");
            writer.line("    handler = this->" + behavior_member(behavior) +
                        ".handler_for_binding(fired);");
            writer.line("    if (handler != 0) {");
            writer.line("        payload = this->" + behavior_member(behavior) +
                        ".payload_for_binding(fired);");
            writer.line("    }");
            writer.line("}");
        }
        if (!callbacks.empty()) {
            writer.open("switch (handler)");
        }
        for (const CallbackSlot& slot : callbacks) {
            const std::optional<std::vector<std::string>> call =
                callback_call(component, bindings, slot, error);
            if (!call) {
                return false;
            }
            writer.line("case " + std::to_string(slot.id) + ":");
            for (const std::string& line : *call) {
                writer.line("    " + line);
            }
            writer.line("    return true;");
        }
        if (!callbacks.empty()) {
            writer.line("default:");
            writer.line(nested ? "    break;" : "    return false;");
            writer.close("");
        }
        // A hook declared in a nested component fires from here (#1217): the owner only knows the
        // fired binding id, so each instance that has behaviors is asked in declaration order and
        // the first one whose behavior maps it runs its handler.
        for (const ComponentInstance* instance : forwarded) {
            writer.line("if (tessera::ui::dispatch_behavior_accelerator_of(" +
                        instance_member(instance->ordinal) + ", fired)) {");
            writer.line("    return true;");
            writer.line("}");
        }
        if (item_behaviors) {
            emit_item_instance_dispatch(writer, plan, "fired", instances);
        }
        if (nested) {
            writer.line("return false;");
        }
        writer.close("");
        writer.line("");
    }
    // Detach in reverse declaration order, as the spec requires (section 8, "order").
    writer.open("void " + component.name + "::detach_behaviors()");
    if (item_behaviors) {
        emit_item_instance_calls(writer, plan, "detach_behaviors", {}, true, &instances);
        writer.line("behavior_router_ = nullptr;");
    }
    for (std::size_t i = forwarded.size(); i-- > 0;) {
        writer.line(instance_member(forwarded[i]->ordinal) + ".detach_behaviors();");
    }
    for (std::size_t i = media.size(); i-- > 0;) {
        writer.line("this->" + media_member(media[i].ordinal) + ".detach();");
    }
    for (std::size_t index = component.behaviors.size(); index-- > 0;) {
        if (!model_backed_behavior(component.behaviors[index])) {
            writer.line("this->" + behavior_member(component.behaviors[index]) + ".detach();");
        }
    }
    if (own_focus) {
        // The lend ends with the attach: a detached component must not act through a router
        // that may already be gone.
        writer.line("focus_manager_ = nullptr;");
    }
    writer.close("");
    writer.line("");
    // The deadline seam (behavior-hooks-v1.md section 8, `tick`; #1376).
    // A focus-only seam has no deadlines of its own or below: naming the parameter would trip
    // -Werror unused-parameter, so the tick body is only emitted when it does work.
    const bool tick_works = own || !media.empty() || !forwarded.empty() || item_behaviors;
    writer.open("void " + component.name +
                (tick_works ? "::tick_behaviors(double now_s)" : "::tick_behaviors(double)"));
    emit_output_hash(writer, output_reads, "outputs_before");
    for (const ir::Behavior& behavior : component.behaviors) {
        if (model_backed_behavior(behavior)) {
            continue;
        }
        writer.line("this->" + behavior_member(behavior) + ".tick(now_s);");
    }
    emit_output_change_check(writer, output_reads);
    for (const MediaSite& site : media) {
        writer.line("this->" + media_member(site.ordinal) + ".tick(now_s);");
    }
    for (const ComponentInstance* instance : forwarded) {
        writer.line(instance_member(instance->ordinal) + ".tick_behaviors(now_s);");
    }
    if (item_behaviors) {
        emit_item_instance_calls(writer, plan, "tick_behaviors", "now_s", false, &instances);
    }
    writer.close("");
    writer.line("");
    return emit_update_behavior_options(writer, component, error);
}

} // namespace tessera::compiler::codegen::internal
