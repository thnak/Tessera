// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <string_view>

// Dynamic `focusGroup` application (docs/specs/jsx-intrinsics-v1/common-and-events.md section 4).
namespace tessera::compiler::codegen::internal {

// Emits the set_focus_group call for an interpolated `focusGroup` string value.
void emit_focus_group_apply(CppWriter& writer, std::string_view node_expr,
                            std::string_view value_expr);

} // namespace tessera::compiler::codegen::internal
