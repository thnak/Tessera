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
    static const char* const kAllowed[] = {"open",
                                           "anchor",
                                           "anchorId",
                                           "anchorFallback",
                                           "anchorPointX",
                                           "anchorPointY",
                                           "layer",
                                           "side",
                                           "align",
                                           "gap",
                                           "ring",
                                           "cutout",
                                           "spotlightPadding",
                                           "ringWidth",
                                           "focus",
                                           "focusScope",
                                           "dismissOnEscape",
                                           "dismissOnOutside",
                                           "persistent",
                                           "priority",
                                           "id"};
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
    for (const char* literal : {"layer", "focus", "id", "anchor", "focusScope", "anchorFallback"}) {
        const auto found = node.props.find(literal);
        std::string_view text;
        if (found != node.props.end() &&
            (!found->second || !is_literal_string(*found->second, text))) {
            report(std::string("`") + literal + "` is a literal string");
        }
    }
    // Issue #1327: `anchorPoint={{ x, y }}` is two numeric props, and a point needs both halves;
    // one alone is a half-written point, not a defaulted coordinate. Reported once, not per half.
    if (node.props.count("anchorPointX") != node.props.count("anchorPointY")) {
        report("`anchorPoint` of an Overlay is `x` and `y` together, not one half");
    }
    // ADR-100: `side`, `align`, `gap` and the dismissal flags are expressions read when the entry
    // opens. A literal is held to the closed set of its kind; anything else is an expression and
    // is type-checked like any prop. The `anchorPoint` halves (#1327) are numeric expressions read
    // the same way, so a numeric literal stands and any other literal kind does not.
    for (const char* name : {"side", "align", "dismissOnEscape", "dismissOnOutside", "persistent",
                             "gap", "ring", "cutout", "spotlightPadding", "ringWidth", "anchorId",
                             "anchorFallback", "anchorPointX", "anchorPointY"}) {
        const auto found = node.props.find(name);
        if (found == node.props.end()) {
            continue;
        }
        if (!found->second) {
            report(std::string("`") + name + "` has no value");
            continue;
        }
        if (found->second->kind != ExprKind::Literal) {
            continue;
        }
        const LiteralValue& value = found->second->literal;
        const std::string_view key = name;
        const bool flag = key == "dismissOnEscape" || key == "dismissOnOutside" ||
                          key == "persistent" || key == "ring" || key == "cutout";
        const bool numeric = key == "gap" || key == "spotlightPadding" || key == "ringWidth" ||
                             key == "anchorPointX" || key == "anchorPointY";
        if (flag ? !std::holds_alternative<bool>(value)
                 : (numeric ? (!std::holds_alternative<std::int64_t>(value) &&
                               !std::holds_alternative<double>(value))
                            : !std::holds_alternative<std::string>(value))) {
            report(std::string("`") + name + "` is a literal of the wrong kind");
        }
        if (key == "anchorId") {
            const auto* text = std::get_if<std::string>(&value);
            if (text != nullptr && text->empty()) {
                report("`anchorId` is a non-empty string");
            }
        }
    }
    for (const char* static_prop :
         {"anchorFallback", "ring", "cutout", "spotlightPadding", "ringWidth"}) {
        const auto found = node.props.find(static_prop);
        if (found != node.props.end() &&
            (!found->second || found->second->kind != ExprKind::Literal)) {
            report(std::string("`") + static_prop + "` is a literal");
        }
    }
    if (const auto found = node.props.find("priority");
        found != node.props.end() &&
        (!found->second || found->second->kind != ExprKind::Literal ||
         !std::holds_alternative<std::int64_t>(found->second->literal))) {
        report("`priority` is a literal integer");
    }
    // `anchor` and `focusScope` are both `ref::` ids (ADR-081 decision 3, the `focus="first"`
    // descent subtree): each must name a declared ref of this component.
    for (const char* ref_prop : {"anchor", "focusScope"}) {
        const auto found = node.props.find(ref_prop);
        if (found == node.props.end() || !found->second) {
            continue;
        }
        std::string_view id;
        const bool declared =
            is_literal_string(*found->second, id) &&
            std::any_of(scope.component->refs.begin(), scope.component->refs.end(),
                        [&](const Ref& ref) { return ref.id == id; });
        if (!declared) {
            report("`" + std::string(ref_prop) + "` names a `ref::` id of this component");
        }
    }
    // `focusScope` narrows where `focusFirst()` descends; without `focus="first"` nothing
    // descends, so the prop would silently do nothing.
    if (node.props.count("focusScope") != 0) {
        std::string_view focus;
        const auto found = node.props.find("focus");
        const bool first = found != node.props.end() && found->second &&
                           is_literal_string(*found->second, focus) && focus == "first";
        if (!first) {
            report("`focusScope` needs `focus=\"first\"` on the same Overlay");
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
