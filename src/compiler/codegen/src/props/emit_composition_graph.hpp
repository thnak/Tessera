// SPDX-License-Identifier: MIT
//
// The component reference graph: the names a component includes, and the cycle check over its
// instances. Split out of emit_composition.cpp, which is at its size limit.

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Appends the name of every component a node tree instantiates, in tree order.
void collect_include_names(const ir::IrModule& module, const ir::Node& node,
                           std::vector<std::string>& names);

// Depth-first visit of the references of `module.components[index]`; false (with `error` set) on a
// cycle or an unknown component. `color` holds one state per component, zero-initialised.
[[nodiscard]] bool visit_reference(const ir::IrModule& module, std::size_t index,
                                   std::vector<int>& color, std::string& error);

} // namespace tessera::compiler::codegen::internal
