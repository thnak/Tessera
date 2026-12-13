// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"
#include "emit_dynamic.hpp"

#include <string>

// Retained per-item slot lists (issue #1191, docs/design/compiler-node-state.md section 6.1 as
// built): a list directly in the slot content of a per-item instance reconciles inside that
// item's record, through the callee's Slot parent. Split out of emit_list.cpp at its size budget.
namespace tessera::compiler::codegen::internal {

class EventAdapter;

// Emits the retained reconcile called from the slot host's per-item walk at the List entry:
// `apply_slot_list_<inner>(Item_<outer>&, parent, position, outer_item, outer_index)` (issue
// #1191): the retained inner list's keyed reconcile over the outer item's own inner table, then
// its per-row content pass. The host walk owns the position and the slot count; this function
// only reconciles at the position it is given.
[[nodiscard]] bool emit_apply_slot_list(CppWriter& writer, const ir::Component& component,
                                        const ir::IrModule& module,
                                        std::span<const ir::RecordType> records,
                                        const DynamicPlan& plan, const ListTemplate& outer,
                                        const ListTemplate& inner,
                                        const std::vector<EventAdapter>& adapters,
                                        const std::vector<DynamicText>& dynamic_text,
                                        const std::vector<DynamicMetadata>& dynamic_metadata,
                                        const std::vector<ControlledInput>& controlled_inputs,
                                        const std::vector<ComponentInstance>& instances,
                                        std::string& error);

} // namespace tessera::compiler::codegen::internal
