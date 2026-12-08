// SPDX-License-Identifier: MIT

#include "codegen_internal.hpp"

#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// A focus call may sit inside an `if` branch of a handler (`if (e.value !== "") { next.focus();
// }`), so the branches are searched too; otherwise the generated base calls `focus_manager_`
// without declaring it.
bool has_focus_action(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::Focus || action.kind == ir::ActionKind::Blur ||
            has_focus_action(action.then_actions) || has_focus_action(action.else_actions)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool component_uses_focus_actions(const ir::Component& component) {
    for (const ir::Handler& handler : component.handlers) {
        if (has_focus_action(handler.actions)) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::compiler::codegen::internal
