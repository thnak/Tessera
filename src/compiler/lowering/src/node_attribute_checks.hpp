// SPDX-License-Identifier: MIT

// Attribute rules independent of the schema property vocabulary (node_attribute_checks.cpp).
#pragma once

#include "node_lowering_internal.hpp"

namespace tessera::compiler::lowering::internal {

// `type="submit"|"reset"` on `<button>` owns the click (issue #1134).
[[nodiscard]] bool check_button_click_owner(NodeState& state, const jsx::JsxNode& element,
                                            const ElementInfo& info);
// A focusable node (`tabIndex`) declares its role and has an accessible name; `autoFocus` needs
// `tabIndex` (issue #226, node_attribute_checks.cpp).
[[nodiscard]] bool check_focusable_semantics(NodeState& state, const jsx::JsxNode& element,
                                             const ir::Node& node);
// An author `className` literal may not use the reserved `tsr-` prefix (ADR-059 section 2).
[[nodiscard]] bool check_reserved_class(NodeState& state, const ir::Node& node, jsx::Span span);

} // namespace tessera::compiler::lowering::internal
