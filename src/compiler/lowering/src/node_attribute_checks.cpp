// SPDX-License-Identifier: MIT

// Attribute checks split from node_attributes.cpp and node_lowering.cpp (keeps those units inside
// the source-size limit), independent of the schema property vocabulary: the
// `<button type="submit"|"reset">` click-owner rule (issue #1134), the semantics a focusable node
// must declare (issue #226) and the reserved `tsr-` class prefix (ADR-059 section 2).

#include "node_attribute_checks.hpp"
#include "node_lowering_internal.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::compiler::lowering::internal {
namespace {

// A name comes from `aria-label`, or from text anywhere in the subtree (the accessible name of a
// button-like role is its content, docs/specs/accessibility-v1.md section 2 name precedence).
bool has_accessible_name(const ir::Node& node) {
    if (node.props.find("aria-label") != node.props.end() || node.text != nullptr) {
        return true;
    }
    return std::any_of(node.children.begin(), node.children.end(),
                       [](const ir::Node& child) { return has_accessible_name(child); });
}

// True when a whitespace-separated class list holds a token of the reserved `tsr-` prefix
// (ADR-059 section 2): that prefix names the tag classes the analysis adds, not author classes.
bool has_reserved_class(std::string_view list) {
    std::size_t at = 0;
    while (at < list.size()) {
        while (at < list.size() && (list[at] == ' ' || list[at] == '\t' || list[at] == '\n')) {
            ++at;
        }
        const std::size_t begin = at;
        while (at < list.size() && list[at] != ' ' && list[at] != '\t' && list[at] != '\n') {
            ++at;
        }
        if (list.substr(begin, at - begin).starts_with("tsr-")) {
            return true;
        }
    }
    return false;
}

} // namespace

// `type="submit"|"reset"` owns the click (#1134): an `onClick` beside it would give one click two
// meanings, whichever attribute is written first.
bool check_button_click_owner(NodeState& state, const jsx::JsxNode& element,
                              const ElementInfo& info) {
    if (info.alias_tag != "button") {
        return true;
    }
    bool owns_click = false;
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        const std::string_view value = attribute.kind == jsx::JsxAttrKind::String
                                           ? std::string_view(attribute.string_value)
                                           : std::string_view();
        owns_click =
            owns_click || (attribute.name == "type" && (value == "submit" || value == "reset"));
    }
    if (!owns_click) {
        return true;
    }
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.name == "onClick") {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "a `<button type=\"submit\"|\"reset\">` clicks its form; it cannot also take "
                      "`onClick`",
                      attribute.span, "move the work into the form's `onSubmit`");
            return false;
        }
    }
    return true;
}

// Issue #226: a focusable `View`/`Text` (`tabIndex`) must declare semantics, because inference is
// allowed only for text and labels (accessibility-v1 G-18). `autoFocus` has no meaning without a
// focusable node.
bool check_focusable_semantics(NodeState& state, const jsx::JsxNode& element,
                               const ir::Node& node) {
    const bool focusable = node.props.find("tabIndex") != node.props.end();
    if (node.props.find("autoFocus") != node.props.end() && !focusable) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`autoFocus` needs `tabIndex` on the same node",
                  element.span, "add `tabIndex={0}`");
        return false;
    }
    if (!focusable) {
        return true;
    }
    if (node.props.find("role") == node.props.end()) {
        fail_node(state, "TESSERA_JSX_FOCUSABLE_NO_ROLE",
                  "a focusable node must declare its role: inference is allowed only for text and "
                  "labels",
                  element.span, "add `role=\"button\"` (or the role that matches the control)");
        return false;
    }
    if (!has_accessible_name(node)) {
        fail_node(state, "TESSERA_JSX_FOCUSABLE_NO_NAME",
                  "a focusable node must have an accessible name", element.span,
                  "add `aria-label=\"...\"` or put text inside the node");
        return false;
    }
    return true;
}

// An author `className` literal may not use the reserved `tsr-` prefix.
bool check_reserved_class(NodeState& state, const ir::Node& node, jsx::Span span) {
    const auto found = node.props.find("className");
    if (found == node.props.end() || !found->second ||
        found->second->kind != ir::ExprKind::Literal) {
        return true;
    }
    const auto* text = std::get_if<std::string>(&found->second->literal);
    if (text == nullptr || !has_reserved_class(*text)) {
        return true;
    }
    fail_node(state, "TESSERA_JSX_RESERVED_CLASS",
              "the `tsr-` class prefix is reserved for the classes the compiler adds to HTML tags",
              span,
              "rename the class; `.tsr-<tag>` may be written in a stylesheet to target a tag");
    return false;
}

} // namespace tessera::compiler::lowering::internal
