// SPDX-License-Identifier: MIT

// Per-component header emission (struct fields and method declarations).

#include "children/emit_dynamic_header.hpp"
#include "children/emit_presence.hpp"
#include "core/emit_common.hpp"
#include "emit_base.hpp"
#include "emit_header.hpp"
#include "emit_header_members.hpp"
#include "emit_snapshot.hpp"
#include "events/emit_event_flow.hpp"
#include "events/emit_layout_observe.hpp"
#include "forms/emit_forms.hpp"
#include "hooks/context_handlers.hpp"
#include "hooks/emit_async_effects.hpp"
#include "hooks/emit_behavior_options.hpp"
#include "hooks/emit_behavior_providers.hpp"
#include "hooks/emit_behaviors.hpp"
#include "hooks/emit_environment.hpp"
#include "hooks/emit_focus.hpp"
#include "hooks/emit_observables.hpp"
#include "hooks/emit_schedule.hpp"
#include "hooks/emit_services.hpp"
#include "media/emit_image_load.hpp"
#include "nodes/emit_composition.hpp"
#include "nodes/emit_markdown.hpp"
#include "nodes/emit_media.hpp"
#include "nodes/emit_suspense.hpp"
#include "plan/emit_dynamic_plan_query.hpp"
#include "plan/emit_metadata.hpp"
#include "plan/emit_multi_root.hpp"
#include "plan/emit_static_names.hpp"
#include "props/emit_collect_instances.hpp"
#include "props/emit_constant_props.hpp"
#include "props/emit_props.hpp"
#include "props/emit_slots.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// Whether a list loop repeats over a constant table of records.
bool loops_over_record_rows(const ir::Node& node, const ir::IrModule& module) {
    const ir::Expr* source = node.loop ? node.loop->source.get() : nullptr;
    while (source != nullptr && !source->operands.empty() &&
           (source->kind == ir::ExprKind::ListFilter || source->kind == ir::ExprKind::ListSlice)) {
        source = source->operands.front().get();
    }
    if (source != nullptr &&
        find_record_type(module, ir::constant_list_element(*source)) != nullptr) {
        return true;
    }
    return std::ranges::any_of(node.children, [&](const ir::Node& child) {
        return loops_over_record_rows(child, module);
    });
}

bool uses_record_types(const ir::Component& component, const ir::IrModule& module) {
    if (loops_over_record_rows(component.root, module)) {
        return true;
    }
    if (module_has_context_handlers(module)) {
        // Handler contexts carry generated carrier structs in the same header.
        return true;
    }
    for (const ir::Prop& prop : component.props) {
        if (find_record_type(module, innermost_record_name(prop.type)) != nullptr) {
            return true;
        }
    }
    // A handler parameter can name a declared record (a custom-element manifest event payload,
    // issue #1432 slice 6): the generated handler signature needs the aggregate header.
    for (const ir::Handler& handler : component.handlers) {
        for (const ir::Param& param : handler.params) {
            if (find_record_type(module, innermost_record_name(param.type)) != nullptr) {
                return true;
            }
        }
    }
    for (const ir::State& state : component.state) {
        if (state.initial != nullptr) {
            if (find_record_type(module, innermost_record_name(state.type)) != nullptr) {
                return true;
            }
        }
    }
    // A `useObservable` of a record type names the aggregate in its cached pointer and accessor.
    for (const ir::Observable& observable : component.observables) {
        if (find_record_type(module, innermost_record_name(observable.type)) != nullptr) {
            return true;
        }
    }
    // A record-typed `useResource` data names the aggregate in its generated accessor (#1525).
    for (const ir::Resource& resource : component.resources) {
        if (find_record_type(module, innermost_record_name(resource.type)) != nullptr) {
            return true;
        }
    }
    // A `useContext` of a record type (ADR-066 item 5): the consumer's environment field is that
    // aggregate.
    for (const ir::Environment& env : component.environment) {
        if (env.provider.rfind("context:", 0) == 0 &&
            find_record_type(module, innermost_record_name(env.type)) != nullptr) {
            return true;
        }
    }
    // A record decoded by a `fetch` step (ADR-075) needs its struct and decoder.
    std::vector<std::string> fetched;
    collect_fetch_types(component, fetched);
    return std::ranges::any_of(fetched, [&](const std::string& type) {
        return find_record_type(module, innermost_record_name(type)) != nullptr;
    });
}

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

} // namespace

bool emit_component_header(const ir::Component& component, const ir::IrModule& module,
                           const std::vector<const ir::Binding*>& bindings,
                           const std::vector<DynamicText>& dynamic_text,
                           const std::vector<DynamicMetadata>& dynamic_metadata,
                           const std::vector<ControlledInput>& controlled_inputs,
                           const DynamicPlan& plan, const FormPlan& forms,
                           const std::vector<ComponentInstance>& instances,
                           const std::vector<CustomElementSite>& custom_elements,
                           GeneratedFile& file, std::string& error) {
    const std::string ns = module.name;
    const std::vector<std::string> includes = component_includes(module, component);
    const std::vector<SlotContext> slot_ctx = slot_contexts(component, module);
    const std::vector<ForwardedContext> forwarded_ctx =
        forwarded_contexts(component, module, instances);
    bool has_props = needs_apply_props(component, instances, module);
    bool has_callback_props = false;
    for (const ComponentInstance& instance : instances) {
        for (const PropBinding& binding : instance.props) {
            has_callback_props = has_callback_props || binding.is_callback();
        }
    }
    for (const ir::Prop& prop : component.props) {
        if (prop.type != "children" && prop.type != "list<element>" &&
            !is_value_prop_type(prop.type, module.types)) {
            has_callback_props = has_callback_props || !callback_prop_type(prop.type).empty();
        }
    }
    CppWriter writer;
    writer.line("// SPDX-License-Identifier: MIT");
    writer.line("// Generated by Tessera codegen from the IR; see docs/design/codegen.md.");
    writer.line(
        "// ADR-040: reshaped into the generated base; the developer class owns the bindings.");
    writer.line("#pragma once");
    writer.line("");
    writer.line("#include \"tessera/ui/scene/component_lifecycle.hpp\"");
    writer.line("#include \"tessera/ui/scene/update_scheduler.hpp\"");
    writer.line("#include \"tessera/ui/scene/state_batch.hpp\"");
    writer.line("#include \"tessera/ui/scene/dirty_mask.hpp\"");
    if (!component.animated_values.empty()) {
        writer.line("#include \"tessera/ui/animation/animated_scalar.hpp\"");
    }
    writer.line("#include \"tessera/ui/scene/event_payloads.hpp\"");
    writer.line("#include \"tessera/ui/scene/state_snapshot.hpp\"");
    if (!controlled_inputs.empty()) {
        writer.line("#include \"tessera/ui/text/text_input_runtime.hpp\"");
    }
    writer.line("#include \"tessera/ui/scene/node.hpp\"");
    emit_presence_header_include(writer, plan);
    // ADR-066 item 3 (list `filter`/`slice`, string methods): only when used, so other goldens keep
    // bytes.
    if (uses_list_ops(component)) {
        writer.line("#include \"tessera/ui/scene/list_ops.hpp\"");
    }
    // An eager keyed list: the duplicate-key hook seam (issue #830) and its reconcile key index.
    if (plan.has_lists) {
        writer.line("#include \"tessera/ui/scene/list_diagnostics.hpp\"");
        writer.line("#include \"tessera/ui/scene/list_reconcile.hpp\"");
    }
    // Generated code constructs `PaintData` by value, and `node.hpp` only forward-declares it: emit
    // the include so every generated header is self-sufficient.
    writer.line("#include \"tessera/ui/scene/paint_data.hpp\"");
    const std::vector<MarkdownSite> markdown_sites = collect_markdown_sites(component.root);
    emit_markdown_header_include(writer, markdown_sites);
    const std::vector<MediaSite> media_sites = collect_media_sites(component.root);
    emit_media_header_include(writer, media_sites);
    if (!slot_ctx.empty() || !forwarded_ctx.empty()) {
        writer.line("#include <functional>");
        writer.line("#include <vector>");
    }
    if (!instances.empty()) {
        writer.line("#include \"tessera/ui/scene/node_ids.hpp\"");
    }
    if (plan.has_virtual || plan_has_windowed_lists(plan)) {
        writer.line("#include \"tessera/ui/virtual/item_geometry.hpp\"");
    }
    if (plan_has_windowed_lists(plan)) {
        writer.line("#include \"tessera/ui/scene/windowing_probe.hpp\"");
        writer.line("#include \"tessera/ui/virtual/windowed_range.hpp\"");
    }
    for (const std::string& include : includes) {
        writer.line("#include \"" + include + ".hpp\"");
    }
    // ADR-051 slice 4: a component naming a declared record includes the module's aggregate struct
    // header; a module without records emits no such file.
    const bool slot_record =
        std::ranges::any_of(slot_ctx, [](const SlotContext& context) { return context.record; });
    if (uses_record_types(component, module) || slot_record) {
        writer.line("#include \"" + module.name + "_types.hpp\"");
    }
    // ADR-050 section 3.1 (AF5): a component that declares a `useService` requirement includes the
    // runtime seam and the project headers that name its service interfaces. Emitted only then, so
    // a component without a requirement gains no include line.
    if (uses_services(component) || forwards_services(instances)) {
        writer.line("#include \"tessera/appfw/service_context.hpp\"");
    }
    if (uses_services(component)) {
        writer.line("#include \"tessera/appfw/service_requirements.hpp\"");
        for (const std::string& header : service_headers(component)) {
            writer.line("#include \"" + header + "\"");
        }
    }
    if (uses_observables(component)) {
        writer.line(std::string("#include \"") + kObservableInclude + "\"");
    }
    emit_form_includes(writer, forms);
    // ADR-067 spike #661 (off by default): the pending-UI model, emitted only for a component that
    // has a `Suspense` node or a transition-marked action.
    for (const std::string& header : pending_headers(component, plan)) {
        writer.line("#include \"" + header + "\"");
    }
    emit_scene_action_includes(writer, component);
    // ADR-064 item 7: the behavior seam. A component with behaviors needs the instance, the
    // registry and the router it attaches through; a component without them includes nothing.
    if (uses_behaviors(component)) {
        writer.line("#include \"tessera/ui/behavior/instance.hpp\"");
        for (const std::string& header : behavior_headers(component)) {
            writer.line("#include \"" + header + "\"");
        }
        writer.line("#include \"tessera/ui/scene/input_dispatch.hpp\"");
    } else if (has_behavior_seam(component, instances)) {
        // Only nested components use behaviors: the owner forwards the seam, needing the router.
        writer.line("#include \"tessera/ui/scene/input_dispatch.hpp\"");
    }
    if (std::any_of(instances.begin(), instances.end(),
                    [](const ComponentInstance& instance) { return instance.behaviors; })) {
        // The nested accelerator dispatch (issue #1217) asks each instance through this helper.
        writer.line("#include \"tessera/ui/scene/behavior_forward.hpp\"");
    }
    const bool observes = observes_size(component, module);
    // One adapter collection serves both the image-load declarations (#1358) and the layout
    // observation declarations; the same walk, so the ordinals agree with emit_source's.
    std::vector<EventAdapter> header_adapters;
    unsigned header_ordinal = 0;
    if (!collect_event_adapters(component.root, component, bindings, controlled_inputs,
                                header_ordinal, header_adapters, error, &plan, false,
                                module.types)) {
        return false;
    }
    const bool has_image_loads = component_has_image_loads(header_adapters);
    if (observes) {
        writer.line("#include \"tessera/ui/layout/layout_observer.hpp\"");
    }
    if (has_image_loads) {
        writer.line("#include \"tessera/ui/paint/image_load.hpp\"");
    }
    // `environment` hook values (issue #692): the consumer set the host pushes a new class through.
    if (has_environment(component)) {
        writer.line("#include \"tessera/ui/responsive/environment_set.hpp\"");
        // A `useMediaQuery` hook parses and evaluates its query with the stylesheet's own evaluator
        // (issue #631), so the base needs the matcher and the media context.
        for (const ir::Environment& env : component.environment) {
            if (env.provider == "media_query") {
                writer.line("#include \"tessera/ui/responsive/media_query_match.hpp\"");
                break;
            }
        }
    }
    writer.line("");
    writer.line("#include <cstdint>");
    if (plan.has_lists) {
        writer.line("#include <array>");
        writer.line("#include <cstddef>");
    }
    if (has_callback_props) {
        writer.line("#include <functional>");
    }
    writer.line("#include <memory>");
    writer.line("#include <optional>");
    writer.line("#include <string>");
    writer.line("#include <string_view>");
    if (uses_services(component)) {
        writer.line("#include <tuple>");
    }
    writer.line("#include <vector>");
    writer.line("");
    emit_static_names_block(writer, module, component); // ADR-120: literal names as constants
    writer.open("namespace " + ns);
    writer.open("namespace gen");
    writer.line("// " + component.id + " (" + component.name + ").");
    // Issue #1199: emits the item structs and fills the capture table used below.
    HandlerCaptureTable capture_table;
    if (!emit_dynamic_item_structs_with_captures(writer, component, bindings, controlled_inputs,
                                                 plan, instances, capture_table, error,
                                                 module.types, custom_elements)) {
        return false;
    }
    writer.open("struct " + component.name);
    writer.line(
        "// Added to every NodeId this component builds. The owner sets it before build() so each");
    writer.line("// instance owns distinct ids (issue #295); a root component keeps 0.");
    writer.line("tessera::ui::NodeId node_id_base_ = 0;");
    if (!emit_value_members(writer, component, module, error)) {
        return false;
    }
    bool router_declared = false;
    for (const ComponentInstance& instance : instances) {
        if (instance.in_template() && (instance.behaviors || instance.focus) &&
            has_behavior_seam(component, instances)) {
            // A per-item instance created after attach_behaviors() joins through this router.
            if (!router_declared) {
                writer.line("// The router attach_behaviors() was given, so an item created later "
                            "joins it.");
                writer.line("tessera::ui::InputRouter* behavior_router_ = nullptr;");
                router_declared = true;
            }
        }
        if (instance.in_template()) {
            continue; // owned per item by the keyed item record, not by a caller member
        }
        writer.line("// Component instance `" + instance.component_id +
                    "` for the node with pre-order index " + std::to_string(instance.ordinal) +
                    " (the instance owns its own state).");
        writer.line(instance.type_name + " " + instance_member(instance.ordinal) + ";");
        for (const PropBinding& binding : instance.props) {
            emit_prop_guard_member(writer, instance, binding, module.types);
        }
    }
    emit_constant_props_member(writer, instances);
    for (const DynamicText& entry : dynamic_text) {
        const std::string suffix = std::to_string(entry.ordinal);
        writer.line("// Interpolated text for the node with pre-order index " + suffix +
                    " (PaintData only; never a layout input).");
        writer.line("tessera::ui::Node* text_node_" + suffix + "_ = nullptr;");
        writer.line("std::string text_node_" + suffix + "_value_;");
        writer.line("std::uint64_t text_node_" + suffix + "_hash_ = 0;");
        writer.line("bool text_node_" + suffix + "_set_ = false;");
    }
    for (const DynamicMetadata& entry : dynamic_metadata) {
        const std::string base = metadata_member(entry);
        writer.line("// Interpolated `" + entry.name +
                    "` metadata; the component owns the string, the node borrows it.");
        writer.line("tessera::ui::Node* " + base + "_node_ = nullptr;");
        writer.line("std::string " + base + "_value_;");
        writer.line("std::uint64_t " + base + "_hash_ = 0;");
        writer.line("bool " + base + "_set_ = false;");
    }
    emit_markdown_declarations(writer, markdown_sites);
    emit_media_declarations(writer, media_sites);
    emit_controlled_fields(writer, controlled_inputs);
    for (const ir::Effect& effect : component.effects) {
        writer.line("// useEffect `" + effect.id +
                    "` state (deps hash, run counter, active flag).");
        writer.line("tessera::ui::EffectState " + member_name(effect.id) + "state_;");
    } // ADR-050 section 3.1 (AF5): the private typed slot of a component that declares a
    // `useService` requirement. Emitted with the other fields so `apply_access` keeps it private.
    if (!emit_behavior_fields(writer, component, error)) {
        return false;
    }
    if (!emit_service_fields(writer, component, instances, error) ||
        !emit_observable_fields(writer, component, module, error)) {
        return false;
    }
    writer.line("");
    emit_dynamic_fields(writer, plan);
    emit_pending_fields(writer, component, plan);
    emit_form_declarations(writer, forms);
    if (component_uses_focus_actions(component)) {
        writer.line(
            "// `ref.focus()` / `ref.blur()` (issue #226) act through the host's FocusManager.");
        writer.line("tessera::ui::FocusManager* focus_manager_ = nullptr;");
        writer.line("void set_focus_manager(tessera::ui::FocusManager* manager) {");
        writer.line("    focus_manager_ = manager;");
        writer.line("}");
    }
    emit_stop_propagation_field(writer, component);
    emit_prevent_default_field(writer, component);
    writer.line("void build(tessera::ui::Node& parent);");
    if (component_takes_slots(component)) {
        if (slot_params(component).size() == 1 && component_takes_children(component)) {
            writer.line(
                "// Callee side of the static children slot: `slot` is the caller's content and");
            writer.line(
                "// is attached where this component places its Slot (ir-v1.md section 3.4).");
        } else {
            writer.line(
                "// Callee side of the slots: one vector of the caller's content per slot,");
            writer.line("// attached where this component places it (ADR-131, ir-v1-slots.md).");
        }
        writer.line("void build(tessera::ui::Node& parent, " + slot_parameter_list(component) +
                    ");");
        emit_slot_members(writer, module, component);
    }
    emit_multi_root_members(writer, module, component, plan);
    writer.line("// Lifecycle: mount() runs effects once; update_effects() re-runs changed deps;");
    writer.line("// unmount() runs cleanups in reverse declaration order.");
    writer.line("void mount();");
    writer.line("void update_effects();");
    writer.line("void unmount();");
    if (has_behavior_seam(component, instances)) {
        // The behavior seam (ADR-064 item 7, behavior-hooks-v1.md section 9): attach after build(),
        // refresh after a dispatch, tick each frame (#1376), detach at teardown (else inert, #641).
        writer.line("// ADR-064 item 7: attach after build(), when every ref holds its node.");
        writer.line("void attach_behaviors(tessera::ui::InputRouter& router);");
        writer.line("// Recompute outputs from the interaction state, after a dispatch; no hash.");
        writer.line("void refresh_behaviors();");
        writer.line(
            "// Drive every deadline once per frame (a Toast timer; #1376). Free with none.");
        writer.line("void tick_behaviors(double now_s);");
        emit_behavior_option_declaration(writer, component);
        writer.line("// Detach in reverse declaration order. Idempotent.");
        writer.line("void detach_behaviors();");
        if (has_behavior_dispatch(component, instances)) {
            writer.line("// Run the callback option bound to a fired accelerator binding (pass");
            writer.line(
                "// InputDispatchResult::accelerator_fired after a dispatch), here or in a");
            writer.line("// nested component. True when a handler ran.");
            writer.line("bool dispatch_behavior_accelerator(std::uint32_t fired);");
        }
    }
    writer.line("");
    writer.line("// Recompute interpolated values; marks Paint|Render only when a value changed.");
    writer.line("void apply_state();");
    if (has_props) {
        writer.line(
            "// Refresh the declared props of the component instances this component owns.");
        writer.line("void apply_props();");
    }
    emit_slot_context_declarations(writer, slot_ctx, forwarded_ctx);
    writer.line(
        "// A hand call: marks every cell dirty, then runs flush_update() (headless tests).");
    writer.line("void update();");
    writer.line("// Runs update_effects() then apply_state() over the dirty cells; the scheduler "
                "calls it.");
    writer.line("void flush_update();");
    emit_dirty_declarations(writer, plan.dirty);
    if (!emit_schedule_declarations(writer, module, component, error)) {
        return false;
    }
    // `environment` hook values (jsx-subset-v1 7.1, #692): fields and host-facing setters, only
    // for a component that reads one, so every other base stays byte-identical.
    emit_environment_declarations(writer, component, module);
    emit_snapshot_declaration(writer);
    emit_custom_element_declarations(writer, custom_elements);
    if (observes) {
        emit_size_observation_declarations(writer, component, module, header_adapters);
    }
    // One tracker member per adapted image node, its pending report, and the flush-time dispatch
    // (#1358, ADR-098). Emitted only for a component that binds one; every other base is unchanged.
    emit_image_load_declarations(writer, header_adapters);
    if (!plan.groups.empty() || !plan.lists.empty() || !plan.stages.empty() ||
        !plan.flow_figures.empty()) {
        emit_dynamic_declarations(writer, plan);
    }
    emit_pending_declarations(writer, component, plan, module.types);
    for (const ir::Handler& handler : component.handlers) {
        // ADR-104 decision 2: the body of an async effect is a coroutine, spawned by the effect
        // host, so it returns the task and takes the run's context.
        if (is_async_effect_handler(component, handler.id)) {
            writer.line("tessera::runtime::Task<void> " +
                        async_run_signature(component, handler, module.types) + ";");
            continue;
        }
        const std::optional<PayloadParams> params =
            handler_params(handler, capture_table, module.types);
        if (!params) {
            return fail(error, "handler `" + handler.id + "` has an unsupported payload record");
        }
        writer.line("void " + method_name(handler.id) + "(" + params->decl + ");");
        if (is_async_event_handler(component, handler)) {
            writer.line("tessera::runtime::Task<void> " +
                        async_run_signature(component, handler, module.types) + ";");
        }
    }
    // ADR-040: the bindings are dispatch thunks into the developer class, not declarations.
    if (!emit_base_members(writer, module, component, bindings, instances, error)) {
        return false;
    }
    writer.close(";");
    writer.close("");
    writer.close("");
    file.path = component.name + ".hpp";
    file.text = std::move(writer.text);
    return true;
}
} // namespace tessera::compiler::codegen::internal
