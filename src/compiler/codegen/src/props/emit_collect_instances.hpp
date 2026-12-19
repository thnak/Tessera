// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// True when the component declares the static `children` slot (ir-v1.md section 3.4).
[[nodiscard]] bool component_takes_children(const ir::Component& component);

// Collects the `Component` nodes of one component's tree in pre-order; sets `error` for the
// deferred forms (a conditional or looped instance, component props, an instance inside a list
// template) and returns false.
[[nodiscard]] bool collect_component_instances(const ir::IrModule& module,
                                               const ir::Component& component,
                                               std::vector<ComponentInstance>& instances,
                                               std::string& error);

} // namespace tessera::compiler::codegen::internal
