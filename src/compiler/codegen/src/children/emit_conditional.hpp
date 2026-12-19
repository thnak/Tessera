// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "plan/emit_dynamic.hpp"

#include <span>
#include <string>

namespace tessera::compiler::codegen::internal {

// Emits one `<Name>::apply_children_<p>()` (emit_conditional.cpp): the deterministic attach/detach
// walk over one parent's child slots.
[[nodiscard]] bool emit_apply_children(CppWriter& writer, const ir::Component& component,
                                       std::span<const ir::RecordType> records,
                                       const DynamicPlan& plan, const DynamicGroup& group,
                                       std::string& error);

// Emits `<Name>::apply_item_children_<p>(Item_<n>&, const T&, std::size_t)`: the same walk for a
// dynamic child set inside a list item, over the item record's own branch slots
// (docs/design/compiler-node-state.md section 4).
[[nodiscard]] bool emit_item_apply_children(CppWriter& writer, const ir::Component& component,
                                            std::span<const ir::RecordType> records,
                                            const DynamicPlan& plan, const DynamicGroup& group,
                                            std::string& error);

} // namespace tessera::compiler::codegen::internal
