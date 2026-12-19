// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

namespace tessera::compiler::codegen::internal {

// Whether a handler holds `ref.focus()` / `ref.blur()`, also inside an `if` branch
// (emit_focus.cpp): the generated base then declares `focus_manager_`.
[[nodiscard]] bool component_uses_focus_actions(const ir::Component& component);

// True when a component instance in the subtree of `node` uses a focus action, directly or through
// its own instances (the transitive half of `component_uses_focus_actions`, for forwarding).
[[nodiscard]] bool node_instances_use_focus(const ir::IrModule& module, const ir::Node& node,
                                            unsigned depth);

// `r.scrollIntoView()` (ADR-110): the header then includes the scroll system.
[[nodiscard]] bool component_uses_scroll_actions(const ir::Component& component);

// The scene-action includes of the header: `scroll.hpp` and `focus.hpp` (emit_focus.cpp).
void emit_scene_action_includes(CppWriter& writer, const ir::Component& component);

} // namespace tessera::compiler::codegen::internal
