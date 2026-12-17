// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"

#include <span>

namespace tessera::compiler::codegen::internal {

// The `Call` kind of `emit_expr` (builtins, string methods, numeric conversions), split out at the
// size budget (`emit_expr_calls.cpp`).
[[nodiscard]] ExprEmission emit_call_expr(const ir::Expr& expr, const ir::Component& component,
                                          const LocalBindings& locals,
                                          std::span<const ir::RecordType> records);

} // namespace tessera::compiler::codegen::internal
