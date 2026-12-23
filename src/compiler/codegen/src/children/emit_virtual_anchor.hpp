// SPDX-License-Identifier: MIT

#pragma once

#include "plan/emit_dynamic.hpp"

#include <span>
#include <string>

// Key anchoring of a generated virtual collection (virtualization-v1.md section 6, issue #1861):
// items inserted or removed above the viewport keep the item at its top where it was. The three
// parts go into `scroll_virtual_<n>` in this order. Nothing here allocates: keys are compared by
// the value hash the realized window already uses.
namespace tessera::compiler::codegen::internal {

// Finds the recorded top item in the new data. Goes before the geometry is grown or resized.
[[nodiscard]] bool emit_virtual_anchor_find(CppWriter& writer, const ir::Component& component,
                                            std::span<const ir::RecordType> records,
                                            const ListTemplate& collection, std::string& error);

// Moves the measured sizes and the window with that item, resizes the geometry to `tessera_rows`
// and shifts the offset.
void emit_virtual_anchor_apply(CppWriter& writer, const ListTemplate& collection);

// Records the item at the viewport top, and the ones after it in case it is removed.
void emit_virtual_anchor_record(CppWriter& writer, const ListTemplate& collection);

} // namespace tessera::compiler::codegen::internal
