// SPDX-License-Identifier: MIT

#include "core/emit_common.hpp"
#include "emit_focus.hpp"

#include <functional>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// A focus call may sit inside an `if` branch of a handler (`if (e.value !== "") { next.focus();
// }`), so the branches are searched too; otherwise the generated base calls `focus_manager_`
// without declaring it.
bool has_focus_action(const std::vector<ir::Action>& actions) {
    for (const ir::Action& action : actions) {
        if (action.kind == ir::ActionKind::Focus || action.kind == ir::ActionKind::Blur ||
            action.kind == ir::ActionKind::OverlayFocusFirst ||
            has_focus_action(action.then_actions) || has_focus_action(action.else_actions) ||
            has_focus_action(action.catch_actions) || has_focus_action(action.finally_actions)) {
            return true;
        }
    }
    return false;
}

} // namespace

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
    const std::function<bool(const ir::Node&)> has_first_overlay =
        [&has_first_overlay](const ir::Node& node) -> bool {
        // A Form focuses its first invalid field on submit, so it takes the lent manager too.
        if (node.kind == ir::NodeKind::Component &&
            (node.component == "comp::Form" || node.component == "comp::FieldArrayRow")) {
            return true;
        }
        if (node.kind == ir::NodeKind::Overlay) {
            const auto found = node.props.find("focus");
            if (found != node.props.end() && found->second &&
                found->second->kind == ir::ExprKind::Literal) {
                const auto* text = std::get_if<std::string>(&found->second->literal);
                if (text != nullptr && *text == "first") {
                    return true;
                }
            }
        }
        for (const ir::Node& child : node.children) {
            if (has_first_overlay(child)) {
                return true;
            }
        }
        return false;
    };
    return has_first_overlay(component.root);
}

bool node_instances_use_focus(const ir::IrModule& module, const ir::Node& node, unsigned depth) {
    if (node.kind == ir::NodeKind::Component) {
        const ir::Component* target = find_module_component(module, node.component);
        // A reference cycle is rejected elsewhere; the depth bound only keeps this walk finite.
        if (target != nullptr && depth < 64 &&
            (component_uses_focus_actions(*target) ||
             node_instances_use_focus(module, target->root, depth + 1))) {
            return true;
        }
    }
    for (const ir::Node& child : node.children) {
        if (node_instances_use_focus(module, child, depth)) {
            return true;
        }
    }
    if (node.fallback && node_instances_use_focus(module, *node.fallback, depth)) {
        return true;
    }
    return node.item_template && node_instances_use_focus(module, *node.item_template, depth);
}

} // namespace tessera::compiler::codegen::internal
