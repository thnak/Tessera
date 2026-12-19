// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

namespace tessera::compiler::codegen::internal {

// ADR-100 (emit_focus.cpp): whether a handler holds `e.stopPropagation()`, also inside an `if`
// branch; the owner then declares `stop_propagation_requested_` and each scene-event adapter that
// calls such a handler reads it back to end the dispatch.
[[nodiscard]] bool handler_stops_propagation(const ir::Handler& handler);

// Issue #1327 (emit_focus.cpp): the same pair for `e.preventDefault()`.
[[nodiscard]] bool handler_prevents_default(const ir::Handler& handler);

[[nodiscard]] bool component_uses_stop_actions(const ir::Component& component);

void emit_stop_propagation_field(CppWriter& writer, const ir::Component& component);

void emit_prevent_default_field(CppWriter& writer, const ir::Component& component);

} // namespace tessera::compiler::codegen::internal
