// SPDX-License-Identifier: MIT
//
// Checking a literal or record value against a declared prop type. Split out of emit_props.cpp,
// which is at its size limit.

#pragma once

#include "codegen_internal.hpp"

#include <span>
#include <string_view>

namespace tessera::compiler::codegen::internal {

// The element type of `list<T>`, or an empty view when `type` is not a list.
[[nodiscard]] std::string_view list_element(std::string_view type);

// The kind name of a literal, for a diagnostic ("integer", "string", ...).
[[nodiscard]] std::string_view literal_kind(const ir::LiteralValue& literal);

// Whether `expr` fits the prop type `type`: a literal must match it, a record-typed prop takes that
// record, a list takes an array checked element-wise. A non-literal expression is accepted.
[[nodiscard]] bool prop_value_matches(std::string_view type, const ir::Expr& expr,
                                      std::span<const ir::RecordType> records);

} // namespace tessera::compiler::codegen::internal
