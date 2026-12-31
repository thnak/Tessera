// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "tessera/compiler/ir/component.hpp"

#include <span>
#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

// The member through which a component reaches the `forms::FieldArray` named `name` (ADR-165):
// its owner's own model, or the one the owner lends a row.
[[nodiscard]] std::string field_array_member(std::string_view name);

// The owner's adapter a row calls on Enter: it submits the Form holding the array.
[[nodiscard]] std::string field_array_row_submit(std::string_view name);

// Lends the owner's model to a row instance before it builds; nothing for any other component.
void emit_field_array_row_wiring(CppWriter& writer, const ir::Component& row,
                                 const std::string& instance);

// The body of a `fieldArray` action (`x.append/insert/remove`).
[[nodiscard]] bool emit_field_array_action(const ir::Action& action, const ir::Component& component,
                                           std::span<const ir::Param> params, std::string& body,
                                           std::string& error);

} // namespace tessera::compiler::codegen::internal
