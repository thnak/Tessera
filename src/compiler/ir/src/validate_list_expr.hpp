// SPDX-License-Identifier: MIT

#pragma once

#include "validate_internal.hpp"

namespace tessera::compiler::ir {

// The list expressions that bind loop-like names (filter, map, reduce, sort) plus slice and concat.
// Split out of validate_expr.cpp (source-size limit); `expr.kind` must be one of those kinds.
void validate_list_expr(ValidationContext& context, const ComponentScope& scope,
                        const LocalNames& locals, const Expr& expr, const SourceSpan& where,
                        bool record_value_allowed = false);

} // namespace tessera::compiler::ir
