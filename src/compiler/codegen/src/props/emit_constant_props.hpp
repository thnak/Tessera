// SPDX-License-Identifier: MIT

// ADR-149 (issue #1893, behind `CodegenOptions::data_driven_template`): the props an owner writes
// once. A constant value and a callback never change, so the owner assigns all of them in one block
// the first time `apply_props()` runs, which is at the start of `build()`. The child is not built
// or attached yet and every bit of its dirty mask is set, so the assignment needs no guard member,
// no dirty gate, no `note_dirty` and no `schedule_update`: those are what the default output
// repeats for each prop.

#pragma once

#include "core/codegen_internal.hpp"
#include "reads/emit_dirty.hpp"

#include <span>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// True when `binding` belongs to the block. A lazy branch's instance and a per-item instance are
// created later and keep their own passes.
[[nodiscard]] bool prop_applied_once(const ComponentInstance& instance, const PropBinding& binding);

// Drops the dependency masks of the props in the block: no gate reads them.
void drop_constant_prop_masks(DirtyPlan& dirty, const std::vector<ComponentInstance>& instances);

// Header: the flag member of the block, when the component has one.
void emit_constant_props_member(CppWriter& writer, const std::vector<ComponentInstance>& instances);

// Source, inside `apply_props()`: the block.
[[nodiscard]] bool emit_constant_props(CppWriter& writer, const ir::Component& owner,
                                       std::span<const ir::RecordType> records,
                                       const std::vector<ComponentInstance>& instances,
                                       std::string& error);

} // namespace tessera::compiler::codegen::internal
