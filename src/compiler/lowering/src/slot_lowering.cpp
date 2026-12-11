// SPDX-License-Identifier: MIT

// ADR-131: slot content passed as an attribute of a component reference
// (docs/specs/ir-v1-slots.md).
// `<Layout header={<Toolbar />}>` lowers to children of the `Component` node that carry
// `slot: "header"` plus the presence prop `header`; `panels={[<A />, <B />]}` lowers to the
// entries of an indexed slot; `header={header}` forwards this component's own named slot. Kept
// apart from component_lowering.cpp, which owns the attribute dispatch.

#include "node_lowering_internal.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

// The callee's declared type of prop `name`, or empty when the callee table does not know it.
std::string_view callee_type(const NodeState& state, const ir::Node& node, std::string_view name) {
    if (state.context.callee_props == nullptr) {
        return {};
    }
    const auto callee = state.context.callee_props->find(node.component);
    if (callee == state.context.callee_props->end()) {
        return {};
    }
    for (const CalleeProp& prop : callee->second) {
        if (prop.name == name) {
            return prop.type;
        }
    }
    return {};
}

// True when the callee table lists the callee, so a prop it does not declare is not a slot.
bool callee_known(const NodeState& state, const ir::Node& node) {
    return state.context.callee_props != nullptr &&
           state.context.callee_props->contains(node.component);
}

bool is_slot_type(std::string_view type) {
    return type == "element" || type == "list<element>";
}

// `null`, `false` and `undefined` render nothing in React, so they pass no slot content.
bool is_absent(const jsx::Expr& value) {
    return value.kind == jsx::ExprKind::Null ||
           (value.kind == jsx::ExprKind::Boolean && !value.boolean) ||
           (value.kind == jsx::ExprKind::Identifier && value.text == "undefined");
}

bool is_jsx_element(const jsx::Expr& value) {
    return value.kind == jsx::ExprKind::Jsx && value.jsx &&
           value.jsx->kind != jsx::JsxKind::Fragment;
}

// True for an array literal whose every element is one JSX element (the entries of a slot list).
bool is_element_array(const jsx::Expr& value) {
    if (value.kind != jsx::ExprKind::Array || value.operands.empty()) {
        return false;
    }
    for (const jsx::ExprPtr& element : value.operands) {
        if (!element || element->kind != jsx::ExprKind::Jsx) {
            return false;
        }
    }
    return true;
}

// The presence of conditional content: `c && <X/>` and `c ? <X/> : null` are present when `c`
// holds, `c ? null : <X/>` when it does not, and two branches are always present.
ir::ExprPtr conditional_presence(NodeState& state, const jsx::Expr& value) {
    if (value.kind == jsx::ExprKind::Binary && value.operands.size() == 2 && value.operands[0]) {
        return lower_node_expression(state, *value.operands[0]);
    }
    if (value.kind == jsx::ExprKind::Conditional && value.operands.size() == 3 &&
        value.operands[0] && value.operands[1] && value.operands[2]) {
        const bool then_absent = is_absent(*value.operands[1]);
        const bool else_absent = is_absent(*value.operands[2]);
        if (then_absent == else_absent) {
            return ir::make_literal(true);
        }
        ir::ExprPtr test = lower_node_expression(state, *value.operands[0]);
        if (!test) {
            return nullptr;
        }
        return then_absent ? ir::make_unary("!", std::move(test)) : std::move(test);
    }
    return ir::make_literal(true);
}

void move_into_slot(ir::Node& holder, std::string_view name, ir::Node& node) {
    for (ir::Node& child : holder.children) {
        child.slot = std::string(name);
        node.children.push_back(std::move(child));
    }
}

} // namespace

std::optional<bool> lower_slot_attribute(NodeState& state, std::string_view name,
                                         const jsx::Expr& value, jsx::Span span, ir::Node& node) {
    const std::string_view declared = callee_type(state, node, name);
    std::string own;
    const std::string_view own_type = own_slot_prop_type(state, value, own);
    const bool control_value = classify_control(value) != ControlKind::None;
    const bool jsx_value =
        value.kind == jsx::ExprKind::Jsx || is_element_array(value) || control_value;
    if (!is_slot_type(declared)) {
        if (!declared.empty()) {
            // A known non-slot prop: JSX there is a mistake; an own slot prop read as a value is
            // its presence (a bool), which the ordinary prop path lowers.
            if (jsx_value) {
                fail_node(state, "TESSERA_IR_SLOT",
                          "prop `" + std::string(name) + "` of `" + node.component + "` is `" +
                              std::string(declared) + "`, not a slot, so it takes no JSX",
                          span, "declare it as `ReactNode` to make it a slot");
                return false;
            }
            return std::nullopt;
        }
        // A listed callee without the prop rejects it on the ordinary path. An unlisted callee:
        // JSX, an element array or an own slot prop is slot content by syntax.
        if (callee_known(state, node) || (!jsx_value && own_type.empty())) {
            return std::nullopt;
        }
    }
    const bool list_slot =
        declared == "list<element>" || (declared.empty() && is_element_array(value));
    if (is_absent(value)) {
        return true; // no content and no presence: the slot stays empty
    }
    if (!own_type.empty()) {
        // Forwarding this component's own slot into the callee's (ADR-131 decision 5).
        if (own_type == "list<element>" || list_slot) {
            fail_node(state, "TESSERA_IR_SLOT",
                      "an indexed slot is not forwarded whole; place one entry with `{" + own +
                          "[i]}` inside an element",
                      span);
            return false;
        }
        ir::Node holder;
        if (!append_slot_node(state, own, nullptr, span, holder)) {
            return false;
        }
        move_into_slot(holder, name, node);
        node.props[std::string(name)] = ir::make_ref("prop::" + own);
        return true;
    }
    ir::Node holder;
    if (list_slot) {
        if (!is_element_array(value)) {
            fail_node(state, "TESSERA_IR_SLOT",
                      "slot `" + std::string(name) +
                          "` is an element list: pass an array literal of JSX elements",
                      span, "write `" + std::string(name) + "={[<A />, <B />]}`");
            return false;
        }
        for (const jsx::ExprPtr& entry : value.operands) {
            if (!is_jsx_element(*entry)) {
                fail_node(state, "TESSERA_IR_SLOT",
                          "an entry of the element list `" + std::string(name) +
                              "` is one element, not a fragment",
                          entry->span);
                return false;
            }
            std::optional<ir::Node> child = make_node(state, *entry->jsx);
            if (!child) {
                return false;
            }
            holder.children.push_back(std::move(*child));
        }
        move_into_slot(holder, name, node);
        return true;
    }
    ir::ExprPtr presence;
    if (value.kind == jsx::ExprKind::Jsx && value.jsx) {
        std::vector<ChildItem> items;
        if (value.jsx->kind == jsx::JsxKind::Fragment) {
            if (!flatten_children(state, *value.jsx, items, false)) {
                return false;
            }
        } else {
            items.push_back(ChildItem{ChildItem::Kind::Element, value.jsx.get(), nullptr});
        }
        if (!append_runs_and_elements(state, items, holder)) {
            return false;
        }
        presence = ir::make_literal(true);
    } else if (control_value) {
        presence = conditional_presence(state, value);
        if (!presence) {
            return false;
        }
        std::vector<ir::Node> produced;
        if (!lower_control_child(state, value, produced)) {
            return false;
        }
        for (ir::Node& child : produced) {
            holder.children.push_back(std::move(child));
        }
    } else {
        fail_node(state, "TESSERA_IR_SLOT",
                  "prop `" + std::string(name) + "` of `" + node.component +
                      "` is a slot: pass JSX, a conditional of JSX, or nothing",
                  span, "wrap text in `<Text>`");
        return false;
    }
    move_into_slot(holder, name, node);
    node.props[std::string(name)] = std::move(presence);
    return true;
}

bool reject_slot_literal(NodeState& state, std::string_view name, jsx::Span span,
                         const ir::Node& node) {
    if (!is_slot_type(callee_type(state, node, name))) {
        return true;
    }
    fail_node(state, "TESSERA_IR_SLOT",
              "prop `" + std::string(name) + "` of `" + node.component +
                  "` is a slot: pass JSX, not a literal",
              span, "wrap text in `<Text>`");
    return false;
}

} // namespace tessera::compiler::lowering::internal
