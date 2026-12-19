// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "elements/emit_custom_elements.hpp"
#include "events/emit_events.hpp"
#include "plan/emit_dynamic.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Emits build_item_<n>(), apply_item_<n>() and apply_list_<n>() for every list template
// (emit_list.cpp). A virtual item template emits apply_virtual_<n>() instead of apply_list_<n>().
// `emit_apply_item` (the per-item content pass) lives in emit_item_content.cpp so emit_list.cpp
// stays within its line budget.
[[nodiscard]] bool emit_apply_item(CppWriter& writer, const ir::Component& component,
                                   std::span<const ir::RecordType> records, const DynamicPlan& plan,
                                   const ListTemplate& list,
                                   const std::vector<ComponentInstance>& instances,
                                   const std::vector<EventAdapter>& adapters,
                                   std::span<const CustomElementSite> custom_elements,
                                   std::string& error);

} // namespace tessera::compiler::codegen::internal
