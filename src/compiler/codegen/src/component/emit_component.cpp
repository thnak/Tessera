// SPDX-License-Identifier: MIT

// Component header/source emission for the C++ codegen slice (docs/design/compiler.md section 11).
//
// ADR-040 (issue #219): the emitted pair is reshaped by emit_base.cpp into one header-only
// `<Name>.g.hpp` declaring `gen::<Name>Base<Self>`; the developer owns every `bind::<id>` body, so
// this TU never emits a protected region.
// Determinism: fields, children, handlers and bindings are emitted in IR order; maps are sorted;
// two-space indent; LF only. Nothing depends on clang-format or the wall clock.

#include "children/emit_lazy_branches.hpp"
#include "children/emit_virtual.hpp"
#include "core/data_driven_scope.hpp"
#include "emit_base.hpp"
#include "emit_component.hpp"
#include "emit_core.hpp"
#include "emit_header.hpp"
#include "emit_source.hpp"
#include "expr/expr_hoist.hpp"
#include "hooks/emit_behavior_providers.hpp"
#include "hooks/emit_environment.hpp"
#include "plan/emit_dynamic_collect.hpp"
#include "props/emit_collect_instances.hpp"
#include "props/emit_constant_props.hpp"
#include "props/emit_item_context.hpp"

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

// The hoisted functions are private members of the base: declared in the class body right before
// `build()`, which every component declares exactly once.
void declare_hoisted_expressions(const ExprHoister& hoister, std::string& header) {
    if (hoister.empty()) {
        return;
    }
    const std::string anchor = "void build(tessera::ui::Node& parent);";
    const std::size_t at = header.find(anchor);
    if (at == std::string::npos) {
        return;
    }
    const std::size_t line_start = header.rfind('\n', at) + 1;
    const std::string indent = header.substr(line_start, at - line_start);
    std::string block;
    for (const std::string& line : hoister.declarations()) {
        block += indent + line + "\n";
    }
    header.insert(line_start, block);
}

} // namespace

bool emit_component(const ir::Component& component, const ir::IrModule& module,
                    std::vector<GeneratedFile>& files, std::string& error, CodegenOptions options) {
    if (component.name.empty()) {
        return fail(error, "a component has no name");
    }
    if (!check_behavior_providers(component, error) ||
        !check_environment_providers(component, error)) {
        return false;
    }
    const std::vector<const ir::Binding*> owned = component_bindings(component, module.bindings);
    // Component composition first: it validates the instance forms and is needed by both files.
    std::vector<ComponentInstance> instances;
    if (!collect_component_instances(module, component, instances, error)) {
        return false;
    }
    fill_item_contexts(module, instances);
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
    drop_constant_prop_masks(plan.dirty, instances);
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
    // Issue #1432: the static CustomElement sites and their resolved event/input bindings.
    std::vector<CustomElementSite> custom_elements;
    if (!collect_custom_elements(component, module, plan, owned, custom_elements, error)) {
        return false;
    }
    GeneratedFile header;
    if (!emit_component_header(component, module, owned, dynamic_text, dynamic_metadata,
                               controlled_inputs, plan, forms, instances, custom_elements, header,
                               error)) {
        return false;
    }
    GeneratedFile source;
    LineMapMarkers markers;
    ExprHoister hoister;
    bool emitted = false;
    {
        const ExprHoistScope hoisting(hoister);
        emitted = emit_source(component, module, owned, dynamic_text, dynamic_metadata,
                              controlled_inputs, plan, forms, instances, custom_elements,
                              options.line_directives ? &markers : nullptr, source, error);
    }
    if (!emitted) {
        return false;
    }
    declare_hoisted_expressions(hoister, header.text);
    GeneratedFile generated;
    if (data_driven_template_enabled()) {
        GeneratedFile bodies;
        if (!emit_generated_core(component, owned, header.text, source.text, generated, bodies,
                                 error, options.line_directives ? &markers : nullptr)) {
            return false;
        }
        files.push_back(std::move(generated));
        files.push_back(std::move(bodies));
        return true;
    }
    if (!emit_generated_base(component, owned, header.text, source.text, generated, error,
                             options.line_directives ? &markers : nullptr)) {
        return false;
    }
    files.push_back(std::move(generated));
    return true;
}

} // namespace tessera::compiler::codegen::internal
