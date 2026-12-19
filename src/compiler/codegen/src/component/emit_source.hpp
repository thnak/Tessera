// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "elements/emit_custom_elements.hpp"
#include "events/emit_controlled.hpp"
#include "forms/form_binding.hpp"
#include "plan/emit_dynamic.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Emits the generated .cpp half of one component: build(), the handlers, the bindings and the
// hoisted expression definitions. `line_markers` is non-null when the `#line` map is on.
[[nodiscard]] bool emit_source(const ir::Component& component, const ir::IrModule& module,
                               const std::vector<const ir::Binding*>& bindings,
                               const std::vector<DynamicText>& dynamic_text,
                               const std::vector<DynamicMetadata>& dynamic_metadata,
                               const std::vector<ControlledInput>& controlled_inputs,
                               const DynamicPlan& plan, const FormPlan& forms,
                               const std::vector<ComponentInstance>& instances,
                               const std::vector<CustomElementSite>& custom_elements,
                               LineMapMarkers* line_markers, GeneratedFile& file,
                               std::string& error);

} // namespace tessera::compiler::codegen::internal
