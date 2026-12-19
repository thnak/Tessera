// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "plan/emit_dynamic.hpp"

namespace tessera::compiler::codegen::internal {

// Generated .cpp file-local helpers: the item-id stride constant and the attach/detach slot
// helpers.
void emit_dynamic_helpers(CppWriter& writer, const DynamicPlan& plan);

} // namespace tessera::compiler::codegen::internal
