// SPDX-License-Identifier: MIT

// Context values of per-item component instances (docs/specs/jsx-subset-v1.md section 7): an
// instance made by `.map` is not a member the owner can name, so the owner keeps the value and
// walks its item tables.

#pragma once

#include "core/codegen_internal.hpp"
#include "plan/emit_dynamic.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Records on every per-item instance of `instances` the contexts it consumes or forwards.
void fill_item_contexts(const ir::IrModule& module, std::vector<ComponentInstance>& instances);

// The owner's `std::optional` member of each recorded value.
void emit_item_context_members(CppWriter& writer, const std::vector<ComponentInstance>& instances);

// Stores `value` for the entry of `instance` named by `setter` and hands it to the live items.
// Emits nothing when the instance takes no such value.
void emit_item_context_push(CppWriter& writer, const DynamicPlan& plan,
                            const ComponentInstance& instance, const std::string& setter,
                            const std::string& value);

} // namespace tessera::compiler::codegen::internal
