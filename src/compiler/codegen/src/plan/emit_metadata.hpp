// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <string_view>
namespace tessera::compiler::codegen::internal {

// The generated member base for one dynamic metadata field (`meta_3_class`).
[[nodiscard]] std::string metadata_member(const DynamicMetadata& entry);

// Emits the node setter for one dynamic metadata value and the dirty mark a selector input needs:
// `node_expr->set_class_name(value_expr);` and so on. Shared by apply_state() (component-level
// metadata) and apply_item_<n>() (per-item metadata, issue #1240).
void emit_metadata_apply(CppWriter& writer, MetadataField field, std::string_view name,
                         std::string_view node_expr, std::string_view value_expr);

} // namespace tessera::compiler::codegen::internal
