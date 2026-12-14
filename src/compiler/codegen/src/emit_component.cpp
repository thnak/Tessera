// SPDX-License-Identifier: MIT

// Component header/source emission for the C++ codegen slice (docs/design/compiler.md section 11).
//
// ADR-040 (issue #219): the emitted pair is reshaped by emit_base.cpp into one header-only
// `<Name>.g.hpp` declaring `gen::<Name>Base<Self>`; the developer owns every `bind::<id>` body, so
// this TU never emits a protected region.
// Determinism: fields, children, handlers and bindings are emitted in IR order; maps are sorted;
// two-space indent; LF only. Nothing depends on clang-format or the wall clock.

#include "codegen_internal.hpp"
#include "emit_async_effects.hpp"
#include "emit_base.hpp"
#include "emit_behavior_options.hpp"
#include "emit_behaviors.hpp"
#include "emit_controlled.hpp"
#include "emit_dirty.hpp"
#include "emit_dynamic.hpp"
#include "emit_environment.hpp"
#include "emit_events.hpp"
#include "emit_flow_figure.hpp"
#include "emit_forms.hpp"
#include "emit_handler_captures.hpp"
#include "emit_image.hpp"
#include "emit_image_load.hpp"
#include "emit_item_captures.hpp"
#include "emit_layout_observe.hpp"
#include "emit_mutations.hpp"
#include "emit_node.hpp"
#include "emit_props.hpp"
#include "emit_schedule.hpp"
#include "emit_slots.hpp"
#include "emit_snapshot.hpp"
#include "emit_stage.hpp"
#include "emit_suspense.hpp"
#include "emit_virtual.hpp"
#include "form_binding.hpp"
#include "interpolation.hpp"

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

std::vector<const ir::Binding*> component_bindings(const ir::Component& component,
                                                   const std::vector<ir::Binding>& bindings) {
    std::vector<const ir::Binding*> result;
    for (const ir::Binding& binding : bindings) {
        if (binding.component == component.id) {
            result.push_back(&binding);
        }
    }
    return result;
}

namespace {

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
                 GeneratedFile& file, std::string& error) {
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
    const bool has_update = has_interpolation || !plan.groups.empty() || has_props ||
                            !plan.overlays.empty() || !plan.stages.empty();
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
    writer.line("");
    writer.open("namespace " + ns);
    writer.open("namespace gen");
    writer.line("");
    if (needs_format || plan.has_lists) {
        emit_format_helpers(writer);
    }
    emit_dynamic_helpers(writer, plan);
    emit_dirty_mask_constants(writer, plan.dirty);
    (void)instances;
    unsigned ordinal = 0;
    std::vector<EventAdapter> adapters;
    if (!collect_event_adapters(component.root, component, bindings, controlled_inputs, ordinal,
                                adapters, error, &plan, false, module.types)) {
        return false;
    }
    append_form_button_adapters(forms, adapters);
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
                                       instances, error)) {
        return false;
    }
    if (!emit_form_source(writer, component, forms, error)) {
        return false;
    }
    if (has_update) {
        if (!emit_apply_state(writer, component, module.types, dynamic_text, dynamic_metadata,
                              controlled_inputs, plan, forms, has_props, error, instances)) {
            return false;
        }
    } else {
        writer.open("void " + component.name + "::apply_state()");
        writer.close("");
        writer.line("");
    }
    if (!emit_dynamic_sources(writer, component, module, plan, adapters, dynamic_text,
                              dynamic_metadata, controlled_inputs, instances, error)) {
        return false;
    }
    if (!emit_stage_sources(writer, component, module, plan, error)) {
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
    emit_dirty_definitions(writer, component);
    if (!emit_schedule_definitions(writer, module, component, instances, plan, error)) {
        return false;
    }
    // `environment` hook values (issue #692): the equality-gated setters the host calls.
    if (!emit_environment_definitions(writer, component, module, plan.dirty, error)) {
        return false;
    }
    if (!emit_slot_context_definitions(writer, component, slot_contexts(component, module),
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
        if (is_async_effect_handler(component, handler.id)) {
            std::string async_error;
            if (!emit_async_handler(writer, component, handler, module.types, has_update,
                                    async_error)) {
                return fail(error, async_error);
            }
            continue;
        }
        const std::optional<PayloadParams> params = handler_params(handler, handler_captures);
        if (!params) {
            return fail(error, "handler `" + handler.id + "` has an unsupported payload record");
        }
        const std::string name = method_name(handler.id);
        writer.open("void " + component.name + "::" + name + "(" + params->decl + ")");
        for (const std::string& param_name : params->names) {
            writer.line("(void)" + param_name + ";");
        }
        if (is_async_event_handler(component, handler)) {
            // ADR-124: the event starts the run; the steps are the `_run` coroutine.
            emit_async_handler_starter(writer, component, handler);
            writer.close("");
            writer.line("");
            std::string async_error;
            if (!emit_async_handler(writer, component, handler, module.types, has_update,
                                    async_error)) {
                return fail(error, async_error);
            }
            continue;
        }
        std::string action_error;
        const std::optional<std::string> body = emit_actions(
            handler.actions, component, handler_action_params(handler, handler_captures),
            module.types, action_error);
        if (!body) {
            return fail(error, action_error);
        }

        std::string_view rest = *body;
        while (!rest.empty()) {
            const std::size_t newline = rest.find('\n');
            const std::string_view line = rest.substr(0, newline);
            if (!line.empty()) {
                writer.line(line);
            }
            if (newline == std::string_view::npos) {
                break;
            }
            rest = rest.substr(newline + 1);
        }
        if (has_update) {
            // An effect body or cleanup is already inside `update_effects()`; only an ordinary
            // event/callback handler flushes the effects it woke.
            const bool effect_owned =
                std::ranges::any_of(component.effects, [&](const ir::Effect& effect) {
                    return effect.handler == handler.id || effect.cleanup == handler.id;
                });
            emit_handler_trailer(writer, component, !effect_owned);
        }
        writer.close("");
        writer.line("");
    }
    // ADR-040: the developer class owns every binding body, so no stub is emitted here.
    (void)bindings;
    writer.close("");
    writer.close("");
    file.path = component.name + ".cpp";
    file.text = std::move(writer.text);
    return true;
}

} // namespace

bool emit_component(const ir::Component& component, const ir::IrModule& module,
                    std::vector<GeneratedFile>& files, std::string& error, CodegenOptions options) {
    if (component.name.empty()) {
        return fail(error, "a component has no name");
    }
    const std::vector<const ir::Binding*> owned = component_bindings(component, module.bindings);
    // Component composition first: it validates the instance forms and is needed by both files.
    std::vector<ComponentInstance> instances;
    if (!collect_component_instances(module, component, instances, error)) {
        return false;
    }
    // The dynamic plan next: it is the authoritative validation of conditional/list forms, so its
    // diagnostics win over the per-collector checks below.
    DynamicPlan plan;
    if (!collect_dynamic_plan(component, module.types, plan, error, &module)) {
        return false;
    }
    if (!mark_lazy_branches(module, plan, instances, error)) {
        return false;
    }
    plan.dirty = make_dirty_plan(component, module.types);
    // The collection-level events of every virtual collection in the plan (onScroll/onEndReached):
    // resolved here so a failing form reports one deterministic error before any file is emitted.
    if (!collect_virtual_events(component, owned, plan, error)) {
        return false;
    }
    // The generated form-state binding of any library `Form` this component owns
    // (form_binding.hpp).
    FormPlan forms;
    if (!collect_form_plan(module, component, forms, error)) {
        return false;
    }
    unsigned ordinal = 0;
    std::vector<DynamicText> dynamic_text;
    if (!collect_dynamic_text(component.root, component, module.types, ordinal, dynamic_text,
                              error)) {
        return false;
    }
    ordinal = 0;
    std::vector<DynamicMetadata> dynamic_metadata;
    if (!collect_dynamic_metadata(component.root, component, module.types, ordinal,
                                  dynamic_metadata, error)) {
        return false;
    }
    ordinal = 0;
    std::vector<ControlledInput> controlled_inputs;
    if (!collect_controlled_inputs(component.root, component, module.types, owned, ordinal,
                                   controlled_inputs, error)) {
        return false;
    }
    GeneratedFile header;
    if (!emit_component_header(component, module, owned, dynamic_text, dynamic_metadata,
                               controlled_inputs, plan, forms, instances, header, error)) {
        return false;
    }
    GeneratedFile source;
    if (!emit_source(component, module, owned, dynamic_text, dynamic_metadata, controlled_inputs,
                     plan, forms, instances, source, error)) {
        return false;
    }
    GeneratedFile generated;
    LineMapMarkers markers;
    if (!emit_generated_base(component, owned, header.text, source.text, generated, error,
                             options.line_directives ? &markers : nullptr)) {
        return false;
    }
    files.push_back(std::move(generated));
    return true;
}

} // namespace tessera::compiler::codegen::internal
