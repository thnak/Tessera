// SPDX-License-Identifier: MIT

// Includes the bundled library components a project references into the lowered module
// (split from module_lowering.cpp).

#pragma once

#include "tessera/compiler/ir/ir.hpp"
#include "tessera/compiler/lowering/hook_lowering.hpp"

#include <span>
#include <vector>

namespace tessera::compiler::lowering::internal {

// `references` holds each project file's component references. A referenced library component is
// appended once unless a component of the same name is already declared in `components`.
void add_referenced_library_components(std::span<const std::span<const ComponentRef>> references,
                                       std::vector<ir::Component>& components);

} // namespace tessera::compiler::lowering::internal
