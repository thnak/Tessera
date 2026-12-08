// SPDX-License-Identifier: MIT

// The structural rules of the `Overlay` node (docs/specs/ir-v1.md section 3.7, ADR-081).

#include "validate_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::compiler::ir {

// ADR-081: an Overlay owns no scene node where it is written. Its one child subtree is built into
// the host's overlay content root, so it needs a parent to sit under, is written once (never per
// list item), and carries only the closed prop set below.
void validate_overlay_node(ValidationContext& context, const ComponentScope& scope,
                           const Node& node, int loop_depth, bool is_root) {
    const auto report = [&](const std::string& message) {
        context.report("TESSERA_IR_OVERLAY", message, node.source);
    };
    if (is_root) {
        report("an Overlay cannot be the component root; wrap it in a container element");
    }
    if (loop_depth > 0) {
        report("an Overlay is not inside a loop template (the host owns one content root per "
               "entry)");
    }
    if (node.condition || node.loop || node.key || node.text || !node.style.empty() ||
        node.fallback || node.item_template) {
        report("an Overlay has no condition, loop, key, text, style, fallback or item template; "
               "`open` is its condition");
    }
    if (node.children.size() != 1) {
        report("an Overlay needs exactly one child subtree");
    } else {
        const Node& child = node.children.front();
        if (child.condition || child.loop || child.kind == NodeKind::Slot) {
            report("the child of an Overlay is one static element, not conditional, looped or a "
                   "Slot");
        }
    }
    static const char* const kAllowed[] = {"open",       "anchor",          "layer",
                                           "side",       "align",           "gap",
                                           "focus",      "dismissOnEscape", "dismissOnOutside",
                                           "persistent", "priority",        "id"};
    for (const auto& [name, value] : node.props) {
        (void)value;
        bool allowed = false;
        for (const char* candidate : kAllowed) {
            allowed = allowed || name == candidate;
        }
        if (!allowed) {
            report("`" + name + "` is not a prop of an Overlay");
        }
    }
    const auto open = node.props.find("open");
    if (open == node.props.end() || !open->second) {
        report("an Overlay needs the `open` prop");
    }
    for (const char* literal : {"layer", "side", "align", "focus", "id", "anchor"}) {
        const auto found = node.props.find(literal);
        std::string_view text;
        if (found != node.props.end() &&
            (!found->second || !is_literal_string(*found->second, text))) {
            report(std::string("`") + literal + "` is a literal string");
        }
    }
    for (const char* literal : {"dismissOnEscape", "dismissOnOutside", "persistent"}) {
        const auto found = node.props.find(literal);
        if (found != node.props.end() &&
            (!found->second || found->second->kind != ExprKind::Literal ||
             !std::holds_alternative<bool>(found->second->literal))) {
            report(std::string("`") + literal + "` is a literal bool");
        }
    }
    for (const char* literal : {"gap", "priority"}) {
        const auto found = node.props.find(literal);
        if (found != node.props.end() &&
            (!found->second || found->second->kind != ExprKind::Literal ||
             (!std::holds_alternative<std::int64_t>(found->second->literal) &&
              !std::holds_alternative<double>(found->second->literal)))) {
            report(std::string("`") + literal + "` is a literal number");
        }
    }
    if (const auto anchor = node.props.find("anchor");
        anchor != node.props.end() && anchor->second) {
        std::string_view id;
        const bool declared =
            is_literal_string(*anchor->second, id) &&
            std::any_of(scope.component->refs.begin(), scope.component->refs.end(),
                        [&](const Ref& ref) { return ref.id == id; });
        if (!declared) {
            report("`anchor` names a `ref::` id of this component");
        }
    }
    for (const auto& [name, target] : node.events) {
        (void)target;
        if (name != "onDismiss") {
            report("an Overlay supports `onDismiss` only, not `" + name + "`");
        }
    }
}

} // namespace tessera::compiler::ir
