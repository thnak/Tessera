// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "elements/emit_custom_elements.hpp"
#include "events/emit_controlled.hpp"
#include "events/emit_events.hpp"
#include "plan/emit_dynamic.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

[[nodiscard]] bool emit_list_sources(CppWriter& writer, const ir::Component& component,
                                     const ir::IrModule& module, const DynamicPlan& plan,
                                     const std::vector<EventAdapter>& adapters,
                                     const std::vector<DynamicText>& dynamic_text,
                                     const std::vector<DynamicMetadata>& dynamic_metadata,
                                     const std::vector<ControlledInput>& controlled_inputs,
                                     const std::vector<ComponentInstance>& instances,
                                     std::span<const CustomElementSite> custom_elements,
                                     std::string& error);

// Emits build_item_<n>(), apply_item_<n>(), apply_list_<n>() and apply_children_<p>() for the plan.
[[nodiscard]] bool emit_dynamic_sources(CppWriter& writer, const ir::Component& component,
                                        const ir::IrModule& module, const DynamicPlan& plan,
                                        const std::vector<EventAdapter>& adapters,
                                        const std::vector<DynamicText>& dynamic_text,
                                        const std::vector<DynamicMetadata>& dynamic_metadata,
                                        const std::vector<ControlledInput>& controlled_inputs,
                                        const std::vector<ComponentInstance>& instances,
                                        std::span<const CustomElementSite> custom_elements,
                                        std::string& error);

// The C++ expression `apply_list_<n>` iterates (a derived source is its cached member).
[[nodiscard]] bool list_source_text(const ListTemplate& list, const ir::Component& component,
                                    std::string& out, std::string& error);

} // namespace tessera::compiler::codegen::internal
