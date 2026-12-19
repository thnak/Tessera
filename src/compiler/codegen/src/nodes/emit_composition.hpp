// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_node.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// True when the callee must record where it placed its Slot: some component of `module` puts a
// conditional or list node directly in the slot content of an instance of `component` (#1171,
// #1179), or the callee's own Slot has conditional or list siblings (#1180).
[[nodiscard]] bool component_needs_slot_position(const ir::IrModule& module,
                                                 const ir::Component& component);

// The generated component headers a component's source/header must include, sorted by name.
[[nodiscard]] std::vector<std::string> component_includes(const ir::IrModule& module,
                                                          const ir::Component& component);

// Emits one `Component` node: its host node, the caller's slot content, and the instance's
// build() call (emit_composition.cpp).
[[nodiscard]] bool emit_component_node(CppWriter& writer, const ir::Node& node,
                                       NodeEmitState& state, std::string& variable,
                                       std::string& error);

// Rejects a reference cycle in the component graph before any file is emitted (a cycle would make
// the generated structs infinitely recursive); true when a cycle was reported.
[[nodiscard]] bool reject_component_cycle(const ir::IrModule& module, std::string& error);

} // namespace tessera::compiler::codegen::internal
