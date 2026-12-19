// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "plan/emit_dynamic.hpp"

#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

// Marks the conditional component instances that are safe to build on their first show (React
// mounts a branch when its condition first holds). A branch stays eager when its instance has slot
// children, behaviors, services, a form role, size observation or a context it reads, because those
// reach the unbuilt instance from the owner's own passes. Sets `DynamicChild::lazy` and
// `ComponentInstance::lazy`. An instance of a `lazy` component that stays eager is a
// `TESSERA_LAZY_INELIGIBLE` error naming the reason (ADR-121); returns false with `error` set.
[[nodiscard]] bool mark_lazy_branches(const ir::IrModule& module, DynamicPlan& plan,
                                      std::vector<ComponentInstance>& instances,
                                      std::string& error);

} // namespace tessera::compiler::codegen::internal
