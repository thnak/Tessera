// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "events/emit_controlled.hpp"
#include "plan/emit_dynamic.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Emits the effect deps-hash helpers, mount/update_effects/unmount and the child-instance
// lifecycle propagation (emit_lifecycle.cpp). Per-item component instances follow the owner's
// lifecycle: they mount when the owner mounts (or when their item is created afterwards), update
// with it, and unmount before their item is dropped.
[[nodiscard]] bool emit_lifecycle(const ir::Component& component, const ir::IrModule& module,
                                  const std::vector<const ir::Binding*>& bindings,
                                  const std::vector<ComponentInstance>& instances,
                                  const DynamicPlan& plan,
                                  const std::vector<ControlledInput>& controlled_inputs,
                                  bool has_image_loads, CppWriter& writer, std::string& error);

} // namespace tessera::compiler::codegen::internal
