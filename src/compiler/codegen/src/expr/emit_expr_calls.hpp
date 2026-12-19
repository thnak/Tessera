// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <span>

namespace tessera::compiler::codegen::internal {

// The `Call` kind of `emit_expr` (builtins, string methods, numeric conversions), split out at the
// size budget (`emit_expr_calls.cpp`).
[[nodiscard]] ExprEmission emit_call_expr(const ir::Expr& expr, const ir::Component& component,
                                          const LocalBindings& locals,
                                          std::span<const ir::RecordType> records);

// Emits `list.findIndex(item[, index] => <bool>)` (issue #1884) over `tessera::ui::find_index_list`
// (or `find_index_list_indexed`). Defined in emit_list_sort.cpp.
[[nodiscard]] ExprEmission emit_list_find_index(const ir::Expr& expr,
                                                const ir::Component& component,
                                                const LocalBindings& locals,
                                                std::span<const ir::RecordType> records);

// The C++ read of a `res::<name>.status|error|data[.field]` reference id (ADR-067 item 1,
// pending-ui-v1.md section 3.4, issue #1525). `.status` and `.error` generate for every resource;
// `.data` only for a typed one: the scalar the view publishes, or the in-place list, record or
// optional through the generated `res_<name>_data()` accessor (the zero value while absent).
[[nodiscard]] ExprEmission emit_resource_ref(const std::string& id, const ir::Component& component);

} // namespace tessera::compiler::codegen::internal
