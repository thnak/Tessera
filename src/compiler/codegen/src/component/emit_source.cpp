// SPDX-License-Identifier: MIT

// The generated .cpp of one component (docs/design/compiler.md section 11): the build() body, the
// handlers, the bindings and the hoisted expression definitions. Split from emit_component.cpp at
// the 500-line limit; emit_component.cpp orchestrates the collectors and calls this.

#include "children/emit_dynamic_helpers.hpp"
#include "children/emit_list.hpp"
#include "children/emit_presence.hpp"
#include "children/interpolation.hpp"
#include "core/emit_common.hpp"
#include "emit_lifecycle.hpp"
#include "emit_snapshot.hpp"
#include "emit_source.hpp"
#include "events/emit_layout_observe.hpp"
#include "expr/emit_expr.hpp"
#include "expr/expr_hoist.hpp"
#include "forms/emit_forms.hpp"
#include "hooks/context_handlers.hpp"
#include "hooks/emit_behaviors.hpp"
#include "hooks/emit_environment.hpp"
#include "hooks/emit_handler_body.hpp"
#include "hooks/emit_mutations.hpp"
#include "hooks/emit_schedule.hpp"
#include "media/emit_image.hpp"
#include "media/emit_image_load.hpp"
#include "nodes/emit_flow_figure.hpp"
#include "nodes/emit_item_captures.hpp"
#include "nodes/emit_media.hpp"
#include "nodes/emit_stage.hpp"
#include "nodes/emit_suspense.hpp"
#include "props/emit_props.hpp"
#include "props/emit_slots.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

bool expr_substitutes(const ir::Expr* expr) {
    if (expr == nullptr) {
        return false;
    }
    for (const ir::TemplatePart& part : expr->parts) {
        if (part.expr != nullptr) {
            return true;
        }
    }
    for (const ir::ExprPtr& operand : expr->operands) {
        if (expr_substitutes(operand.get())) {
            return true;
        }
    }
    for (const ir::RecordField& field : expr->fields) {
        if (expr_substitutes(field.value.get())) {
            return true;
        }
    }
    return false;
}

bool actions_substitute(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        bool found =
            expr_substitutes(action.value.get()) || expr_substitutes(action.guard.get()) ||
            actions_substitute(action.then_actions) || actions_substitute(action.else_actions) ||
            actions_substitute(action.catch_actions) || actions_substitute(action.finally_actions);
        for (const ir::ExprPtr& arg : action.args) {
            found = found || expr_substitutes(arg.get());
        }
        if (found) {
            return true;
        }
    }
    return false;
}

// A handler argument such as `navigate(\`/note/\${id}\`)` formats through the per-file helpers
// the text bindings use, so they must be emitted for it too (#1222).
bool handlers_substitute(const ir::Component& component) {
    for (const ir::Handler& handler : component.handlers) {
        if (actions_substitute(handler.actions)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool emit_source(const ir::Component& component, const ir::IrModule& module,
                 const std::vector<const ir::Binding*>& bindings,
                 const std::vector<DynamicText>& dynamic_text,
                 const std::vector<DynamicMetadata>& dynamic_metadata,
                 const std::vector<ControlledInput>& controlled_inputs, const DynamicPlan& plan,
                 const FormPlan& forms, const std::vector<ComponentInstance>& instances,
                 const std::vector<CustomElementSite>& custom_elements,
                 LineMapMarkers* line_markers, GeneratedFile& file, std::string& error) {
    const bool has_interpolation = !dynamic_text.empty() || !dynamic_metadata.empty();
    const bool needs_format =
        has_interpolation || handlers_substitute(component) || component_mixed_concat(component);
    bool has_props = needs_apply_props(component, instances, module);
    bool has_callbacks = false;
    for (const ComponentInstance& instance : instances) {
        for (const PropBinding& binding : instance.props) {
            has_callbacks = has_callbacks || binding.is_callback();
        }
    }
    const std::vector<MediaSite> media_sites = collect_media_sites(component.root);
    const bool has_update = has_interpolation || !plan.groups.empty() || has_props ||
                            !plan.overlays.empty() || !plan.stages.empty() ||
                            !custom_elements.empty() || !media_sites.empty();
    const bool takes_children = component_takes_slots(component);
    // ADR-131: a component with named or indexed slots takes one vector per slot; one with only
    // `children` keeps the single-vector signature it always had.
    const std::vector<SlotParam> slot_list = slot_params(component);
    const std::string ns = module.name;
    CppWriter writer;
    writer.line("// SPDX-License-Identifier: MIT");
    writer.line("// Generated by Tessera codegen from the IR; see docs/design/codegen.md.");
    writer.line(
        "// ADR-040: reshaped into the generated base; the developer class owns the bindings.");
    writer.line("#include \"" + component.name + ".hpp\"");
    writer.line("");
    writer.line("#include <memory>");
    writer.line("#include <utility>");
    if (takes_children || has_props || plan.has_lists) {
        writer.line("#include <vector>");
    }
    if (has_props) {
        writer.line("#include <string>");
    }
    if (has_callbacks) {
        writer.line("#include <functional>");
    }
    if (needs_format || plan.has_lists) {
        writer.line("#include <charconv>");
        writer.line("#include <cstdint>");
        writer.line("#include <string>");
        writer.line("#include <string_view>");
    }
    if (plan.has_lists) {
        writer.line("#include <array>");
        writer.line("#include <cstddef>");
    }
    if (tree_uses_remote_images(component.root)) {
        writer.line("#include \"tessera/ui/paint/remote_image_binding.hpp\"");
    }
    if (plan.has_virtual) {
        writer.line("#include \"tessera/ui/virtual/scroll_anchor.hpp\"");
        writer.line("#include \"tessera/ui/virtual/inline_px.hpp\"");
    }
    emit_custom_element_includes(writer, custom_elements);
    writer.line("");
    writer.open("namespace " + ns);
    writer.open("namespace gen");
    writer.line("");
    if (needs_format || plan.has_lists) {
        emit_format_helpers(writer);
    }
    emit_dynamic_helpers(writer, plan);
    emit_custom_element_helpers(writer, custom_elements);
    emit_dirty_mask_constants(writer, plan.dirty);
    (void)instances;
    unsigned ordinal = 0;
    std::vector<EventAdapter> adapters;
    if (!collect_event_adapters(component.root, component, bindings, controlled_inputs, ordinal,
                                adapters, error, &plan, false, module.types)) {
        return false;
    }
    append_form_button_adapters(forms, adapters);
    if (!emit_context_provider_thunks(writer, component, module, bindings, error)) {
        return false;
    }
    emit_event_adapters(writer, component.name, adapters);
    emit_item_capture_adapters(writer, component.name, adapters);
    emit_controlled_adapters(writer, component.name, controlled_inputs);
    emit_form_adapters(writer, component, forms);
    // Image load outcome (#1358, ADR-098): a component that binds `Image onLoad`/`onError` gets the
    // flush-time dispatcher. No adapters, no definition (and flush_update emits no call).
    emit_image_load_dispatch(writer, component.name, adapters);
    if (takes_children) {
        writer.open("void " + component.name + "::build(tessera::ui::Node& parent)");
        std::string empty_slots;
        for (std::size_t i = 0; i < slot_list.size(); ++i) {
            empty_slots += ", {}";
        }
        writer.line("build(parent" + empty_slots + ");");
        writer.close("");
        writer.line("");
        writer.open("void " + component.name + "::build(tessera::ui::Node& parent, " +
                    slot_parameter_list(component) + ")");
    } else {
        writer.open("void " + component.name + "::build(tessera::ui::Node& parent)");
    }
    for (const SlotParam& param : slot_list) {
        if (param.indexed) {
            // Issue #1610: `panels.length` is the caller's entry count, known from here on.
            writer.line("this->" + slot_ident(param.name) +
                        "_entries_ = static_cast<std::int32_t>(" + slot_ident(param.name) +
                        ".size());");
        }
        if (!tree_places_slot(component.root, param.name)) {
            writer.line("(void)" + slot_ident(param.name) + "; // the component declares `" +
                        (param.name.empty() ? std::string("children") : param.name) +
                        "` but places no Slot");
        }
    }
    // `useId` (ADR-066 item 1): the value is derived from the instance identity, which the owner
    // sets before build() (`node_id_base_`), plus the call ordinal. Computing it here rather than
    // in a constructor is what makes it stable across a re-render and distinct per instance: the
    // base is fixed for the life of the instance, and the ordinal is the declaration order.
    for (const ir::Environment& env : component.environment) {
        if (env.provider != "id") {
            continue;
        }
        writer.line(member_name(env.id) + " = \"t\" + std::to_string(node_id_base_) + \"-\" + \"" +
                    env.name + "\";");
    }
    // A state whose initial reads a prop starts at the caller's value: the member initializer ran
    // at construction, before the owner's apply_props() wrote the prop (issue #1055). Seeded once,
    // so a rebuild never resets the state. It is seeded before this component's own apply_props()
    // so a child instance whose prop reads the state gets the seeded value (#1072).
    for (const ir::State& state : component.state) {
        if (!state.initial || !reads_prop(*state.initial)) {
            continue;
        }
        const ExprEmission initial = emit_initializer_expr(*state.initial, component);
        if (!initial.error.empty()) {
            return fail(error, initial.error);
        }
        writer.line("if (!" + state_seeded_name(state.id) + ") {");
        ++writer.indent;
        writer.line(state_seeded_name(state.id) + " = true;");
        writer.line(member_name(state.id) + " = " + initial.text + ";");
        --writer.indent;
        writer.line("}");
    }
    if (has_props) {
        // The declared props of every owned instance are assigned before any child build() runs, so
        // the callee's build reads its prop members (docs/specs/component-model-v1.md section 3).
        writer.line("apply_props();");
    }
    // Seed the form controller and resolve the Field props before any slot content is built.
    emit_form_build_calls(writer, forms);
    NodeEmitState state{component,        adapters,          dynamic_text,
                        dynamic_metadata, controlled_inputs, &plan};
    state.module = &module;
    state.instances = &instances;
    state.forms = &forms;
    state.capture_adapters = &adapters;
    state.slot_variable = takes_children ? "slot" : std::string();
    state.markers = line_markers;
    std::string root_variable;
    if (!emit_node(writer, component.root, state, root_variable, error)) {
        return false;
    }
    if (component.root.kind != ir::NodeKind::Fragment) {
        writer.line("parent.add_child(std::move(" + root_variable +
                    "));"); // ADR-133: else appended
    }
    // ADR-135: a `<FlowFigure>` is static data, so its figure is compiled once here; a later slice
    // that lets it read state adds an update pass beside this build call.
    emit_flow_figure_build(writer, plan);
    if (has_update) {
        writer.line("apply_state();");
    }
    writer.close("");
    writer.line("");
    // The lazy conditional branches: each is built by its own function on its first show.
    for (const auto& [branch_ordinal, branch_body] : state.lazy_bodies) {
        writer.open("void " + component.name + "::build_branch_" + std::to_string(branch_ordinal) +
                    "()");
        writer.text += branch_body;
        writer.close("");
        writer.line("");
    }
    if (!emit_apply_props_with_context(writer, component, module, module.types, plan.dirty,
                                       instances, plan, error)) {
        return false;
    }
    if (!emit_form_source(writer, component, forms, error)) {
        return false;
    }
    if (has_update) {
        if (!emit_apply_state(writer, component, module.types, dynamic_text, dynamic_metadata,
                              controlled_inputs, plan, forms, has_props, !custom_elements.empty(),
                              error, instances)) {
            return false;
        }
    } else {
        writer.open("void " + component.name + "::apply_state()");
        writer.close("");
        writer.line("");
    }
    if (!emit_dynamic_sources(writer, component, module, plan, adapters, dynamic_text,
                              dynamic_metadata, controlled_inputs, instances, custom_elements,
                              error)) {
        return false;
    }
    if (!emit_presence_sources(writer, component, plan, instances, custom_elements, error)) {
        return false;
    }
    if (!emit_stage_sources(writer, component, module, plan, error)) {
        return false;
    }
    if (!emit_media_sources(writer, component, module.types, media_sites, error)) {
        return false;
    }
    if (!emit_flow_figure_sources(writer, component, plan, error)) {
        return false;
    }
    // ADR-067 spike #661: the boundary swap and the fake-resource seams.
    if (!emit_pending_sources(writer, component, plan, error)) {
        return false;
    }
    if (!emit_mutation_sources(writer, component, error)) {
        return false;
    }
    if (!emit_lifecycle(component, module, bindings, instances, plan, controlled_inputs,
                        component_has_image_loads(adapters), writer, error)) {
        return false;
    }
    if (!emit_custom_element_methods(writer, component, custom_elements, plan, module, error)) {
        return false;
    }
    emit_dirty_definitions(writer, component);
    if (!emit_schedule_definitions(writer, module, component, instances, plan, error)) {
        return false;
    }
    // `environment` hook values (issue #692): the equality-gated setters the host calls.
    if (!emit_environment_definitions(writer, component, module, plan.dirty, error)) {
        return false;
    }
    if (!emit_slot_context_definitions(writer, component, module, slot_contexts(component, module),
                                       error) ||
        !emit_forwarded_context_definitions(writer, component,
                                            forwarded_contexts(component, module, instances))) {
        return false;
    }
    emit_snapshot_definition(writer, component);
    emit_size_observation_definitions(writer, component, module, adapters, instances);
    emit_controlled_accessors(writer, component, controlled_inputs);
    if (!emit_behavior_wiring(writer, component, bindings, instances, plan, error)) {
        return false;
    }
    HandlerCaptureTable handler_captures;
    if (!collect_handler_captures(component, plan, handler_captures, error, module.types)) {
        return false;
    }
    for (const ir::Handler& handler : component.handlers) {
        if (!emit_handler_method(writer, component, handler, handler_captures, module.types,
                                 has_update, error)) {
            return false;
        }
    }
    // ADR-040: the developer class owns every binding body, so no stub is emitted here.
    (void)bindings;
    if (const ExprHoister* hoister = active_hoister(); hoister != nullptr && !hoister->empty()) {
        hoister->write_definitions(writer, component.name);
    }
    writer.close("");
    writer.close("");
    file.path = component.name + ".cpp";
    file.text = std::move(writer.text);
    return true;
}

} // namespace tessera::compiler::codegen::internal
