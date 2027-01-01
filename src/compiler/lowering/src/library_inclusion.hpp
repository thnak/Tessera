// SPDX-License-Identifier: MIT

// Includes the bundled library components a project references into the lowered module
// (split from module_lowering.cpp).

#pragma once

#include "component_shadowing.hpp"
#include "tessera/compiler/lowering/hook_lowering.hpp"

#include <span>
#include <vector>

namespace tessera::compiler::lowering::internal {

// `references` holds each project file's component references. A referenced library component is
// appended once (renamed when the application has a component of its name) unless a component of
// the same name is already declared in `components`.
void add_referenced_library_components(std::span<const std::span<const ComponentRef>> references,
                                       const ComponentShadowing& shadowing,
                                       std::vector<ir::Component>& components);

// Issue #1140 item 1: when a lowered tree names `comp::Field` without an import (the synthesized
// label+input pair), append the bundled `Field` declaration and its parts, unless a project
// component named `Field` already won.
void add_synthesized_field_components(std::vector<ir::Component>& components);

} // namespace tessera::compiler::lowering::internal
