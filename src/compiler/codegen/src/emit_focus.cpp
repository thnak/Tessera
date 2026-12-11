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
            has_focus_action(action.then_actions) || has_focus_action(action.else_actions) ||
            has_focus_action(action.catch_actions) || has_focus_action(action.finally_actions)) {
            return true;
        }
    }
    return false;
}

// ADR-100: `e.stopPropagation()`, also inside an `if` branch.
bool has_stop_action(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::StopPropagation ||
            has_stop_action(action.then_actions) || has_stop_action(action.else_actions) ||
            has_stop_action(action.catch_actions) || has_stop_action(action.finally_actions)) {
            return true;
        }
    }
    return false;
}

// Issue #1327: `e.preventDefault()`, also inside an `if` branch.
bool has_prevent_action(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::PreventDefault ||
            has_prevent_action(action.then_actions) || has_prevent_action(action.else_actions) ||
            has_prevent_action(action.catch_actions) ||
            has_prevent_action(action.finally_actions)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool handler_stops_propagation(const ir::Handler& handler) {
    return has_stop_action(handler.actions);
}

bool handler_prevents_default(const ir::Handler& handler) {
    return has_prevent_action(handler.actions);
}

bool component_uses_stop_actions(const ir::Component& component) {
    for (const ir::Handler& handler : component.handlers) {
        if (handler_stops_propagation(handler)) {
            return true;
        }
    }
    return false;
}

void emit_stop_propagation_field(CppWriter& writer, const ir::Component& component) {
    if (!component_uses_stop_actions(component)) {
        return;
    }
    writer.line("// `e.stopPropagation()` (ADR-100): a handler sets this; the event adapter that");
    writer.line("// called it reads it back and ends the scene dispatch.");
    writer.line("bool stop_propagation_requested_ = false;");
}

void emit_prevent_default_field(CppWriter& writer, const ir::Component& component) {
    bool uses = false;
    for (const ir::Handler& handler : component.handlers) {
        uses = uses || handler_prevents_default(handler);
    }
    if (!uses) {
        return;
    }
    writer.line("// `e.preventDefault()` (issue #1327): a handler sets this; the event adapter");
    writer.line("// that called it reads it back and marks the scene event prevent_default.");
    writer.line("bool prevent_default_requested_ = false;");
}

namespace {

bool has_scroll_action(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::ScrollIntoView ||
            action.kind == ir::ActionKind::ScrollTo || action.kind == ir::ActionKind::ScrollBy ||
            has_scroll_action(action.then_actions) || has_scroll_action(action.else_actions) ||
            has_scroll_action(action.catch_actions) || has_scroll_action(action.finally_actions)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool component_uses_scroll_actions(const ir::Component& component) {
    for (const ir::Handler& handler : component.handlers) {
        if (has_scroll_action(handler.actions)) {
            return true;
        }
    }
    return false;
}

void emit_scene_action_includes(CppWriter& writer, const ir::Component& component) {
    if (component_uses_scroll_actions(component)) {
        writer.line("#include \"tessera/ui/scene/scroll.hpp\"");
    }
    if (component_uses_focus_actions(component)) {
        writer.line("#include \"tessera/ui/scene/focus.hpp\"");
    }
}

bool component_uses_focus_actions(const ir::Component& component) {
    for (const ir::Handler& handler : component.handlers) {
        if (has_focus_action(handler.actions)) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::compiler::codegen::internal
