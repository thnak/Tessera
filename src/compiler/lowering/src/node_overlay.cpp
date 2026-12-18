// SPDX-License-Identifier: MIT

// `<Overlay>` attributes (ADR-081, docs/specs/jsx-intrinsics-v1/elements-other.md section 4.2): the
// closed tokens and numeric ranges of its literal props, the `anchor` ref and the `anchorPoint`
// point (#1327).

#include "node_lowering_internal.hpp"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::lowering::internal {

// ADR-081: the closed tokens and numeric ranges of an `<Overlay>` literal prop. Other elements
// pass.
bool check_overlay_literal(NodeState& state, const ElementInfo& element, std::string_view name,
                           const ir::Expr& value, jsx::Span span) {
    if (element.row->tag != "Overlay") {
        return true;
    }
    // `gap={-1}` lowers to a unary minus over a literal (the prop is an expression since ADR-100),
    // so a negative number written out is still caught here rather than clamped at run time.
    if ((name == "gap" || name == "spotlightPadding" || name == "ringWidth") &&
        value.kind == ir::ExprKind::Unary && value.op == "-" && value.operands.size() == 1 &&
        value.operands[0] && value.operands[0]->kind == ir::ExprKind::Literal &&
        (std::holds_alternative<std::int64_t>(value.operands[0]->literal) ||
         std::holds_alternative<double>(value.operands[0]->literal))) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + std::string(name) + "` of `<Overlay>` is a number of at least 0", span);
        return false;
    }
    if (value.kind != ir::ExprKind::Literal) {
        return true;
    }
    const auto token_in = [&](std::initializer_list<std::string_view> tokens) {
        const auto* text = std::get_if<std::string>(&value.literal);
        if (text != nullptr) {
            for (const std::string_view token : tokens) {
                if (*text == token) {
                    return true;
                }
            }
        }
        std::string list;
        for (const std::string_view token : tokens) {
            list += (list.empty() ? "\"" : ", \"") + std::string(token) + "\"";
        }
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + std::string(name) + "` of `<Overlay>` is one of " + list, span);
        return false;
    };
    if (name == "layer") {
        return token_in({"overlay", "modal", "tooltip", "toast"});
    }
    if (name == "side") {
        return token_in({"top", "bottom", "start", "end", "center"});
    }
    if (name == "align") {
        return token_in({"start", "center", "end"});
    }
    if (name == "anchorFallback") {
        return token_in({"close", "center"});
    }
    if (name == "anchorId") {
        const auto* text = std::get_if<std::string>(&value.literal);
        if (text == nullptr || text->empty()) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`anchorId` of `<Overlay>` is a non-empty string", span);
            return false;
        }
        return true;
    }
    if (name == "focus") {
        // `first` (OverlayFocus::First): the popup opens without taking focus (a listbox that
        // opens while typing) and a later `focus_first` — the input's ArrowDown — moves into it.
        return token_in({"content", "none", "first"});
    }
    if (name == "id") {
        const auto* text = std::get_if<std::string>(&value.literal);
        if (text == nullptr || text->empty()) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "`id` of `<Overlay>` is a non-empty string",
                      span);
            return false;
        }
        return true;
    }
    if (name == "gap" || name == "priority" || name == "spotlightPadding" || name == "ringWidth") {
        const auto* whole = std::get_if<std::int64_t>(&value.literal);
        const auto* real = std::get_if<double>(&value.literal);
        const bool number = whole != nullptr || real != nullptr;
        const bool non_negative =
            name == "gap" || name == "spotlightPadding" || name == "ringWidth";
        const bool negative = non_negative && ((whole != nullptr && *whole < 0) ||
                                               (real != nullptr && !(*real >= 0.0)));
        if (!number || negative || (name == "priority" && whole == nullptr)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      non_negative
                          ? "`" + std::string(name) + "` of `<Overlay>` is a number of at least 0"
                          : "`priority` of `<Overlay>` is an integer",
                      span);
            return false;
        }
        return true;
    }
    if (name == "ring" || name == "cutout" || name == "dismissOnEscape" ||
        name == "dismissOnOutside" || name == "persistent") {
        if (!std::holds_alternative<bool>(value.literal)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`" + std::string(name) + "` of `<Overlay>` is a boolean flag", span);
            return false;
        }
        return true;
    }
    return true;
}

// `anchor={ref}` of an `<Overlay>` (ADR-081 decision 3): a `useRef` name, resolved to a node when
// the overlay opens. The IR keeps the ref id as a literal string.
bool lower_overlay_anchor(NodeState& state, const jsx::Expr& value, jsx::Span span,
                          ir::Node& node) {
    if (value.kind != jsx::ExprKind::Identifier) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`anchor` must name a `useRef`", span,
                  "write `anchor={triggerRef}` with `const triggerRef = useRef<View>(null)`");
        return false;
    }
    const NamedRef* ref = state.hooks.find_ref(value.text);
    if (ref == nullptr) {
        fail_node(state, "TESSERA_IR_UNRESOLVED",
                  "`" + value.text + "` is not a `useRef` of this component", span);
        return false;
    }
    state.overlay_anchors.push_back({ref->id, span});
    node.props["anchor"] = ir::make_literal(ref->id);
    return true;
}

// `focusScope={ref}` of an `<Overlay focus="first">`: the subtree a handler's `focusFirst()`
// descends into, instead of the whole child — a sheet's panel host inside a child that also
// carries a handle, whose first button would otherwise take the descent. The IR keeps the ref
// id as a literal string, like `anchor`; whether the ref is attached inside the child is
// checked once the tree is lowered (node_lowering.cpp, the `overlay_anchors` pass).
bool lower_overlay_focus_scope(NodeState& state, const jsx::Expr& value, jsx::Span span,
                               ir::Node& node) {
    if (value.kind != jsx::ExprKind::Identifier) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`focusScope` must name a `useRef`", span,
                  "write `focusScope={panelRef}` with `const panelRef = useRef<View>(null)`");
        return false;
    }
    const NamedRef* ref = state.hooks.find_ref(value.text);
    if (ref == nullptr) {
        fail_node(state, "TESSERA_IR_UNRESOLVED",
                  "`" + value.text + "` is not a `useRef` of this component", span);
        return false;
    }
    state.overlay_anchors.push_back({ref->id, span});
    node.props["focusScope"] = ir::make_literal(ref->id);
    return true;
}

namespace {

// The `{ key: value }` member `key` of an object literal, or null when absent (the same lookup
// node_image_sources.cpp keeps local there).
const jsx::Expr* object_member(const jsx::Expr& object, std::string_view key) {
    for (const jsx::ObjectProperty& property : object.properties) {
        if (property.key == key) {
            return property.value.get();
        }
    }
    return nullptr;
}

} // namespace

// `anchorPoint={{ x, y }}` of an `<Overlay>` (issue #1327, ADR-081 decision 3): a point in window
// logical px for a context menu at the pointer. An object literal has no plain IR expression form
// (expression_lowering.cpp rejects one outside `style`/`props`/record props), so -- like `sources`
// (node_image_sources.cpp) -- it lowers structurally: each coordinate is a numeric expression
// stored as its own prop, `anchorPointX`/`anchorPointY`, which codegen hands to
// `OverlayBinding::set_anchor_point` on every update. A coordinate that is a string or boolean
// literal is not a number and is refused here; a non-finite runtime value counts as 0 in the
// binding.
bool lower_overlay_anchor_point(NodeState& state, const jsx::Expr& value, jsx::Span span,
                                ir::Node& node) {
    constexpr std::string_view kHint = "write `anchorPoint={{ x: menuX, y: menuY }}`";
    if (value.kind != jsx::ExprKind::Object || value.spread_base != nullptr ||
        !value.computed_keys.empty()) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`anchorPoint` of `<Overlay>` is an object literal `{ x, y }`", span, kHint);
        return false;
    }
    for (const jsx::ObjectProperty& property : value.properties) {
        if (property.key != "x" && property.key != "y") {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`anchorPoint` of `<Overlay>` takes only `x` and `y`, not `" + property.key +
                          "`",
                      property.key_span, kHint);
            return false;
        }
    }
    const jsx::Expr* coordinates[2] = {object_member(value, "x"), object_member(value, "y")};
    constexpr std::string_view kNames[2] = {"anchorPointX", "anchorPointY"};
    constexpr std::string_view kKeys[2] = {"x", "y"};
    for (std::size_t index = 0; index < 2; ++index) {
        if (coordinates[index] == nullptr) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`anchorPoint` of `<Overlay>` needs both an `x` and a `y`", span, kHint);
            return false;
        }
        ir::ExprPtr lowered = lower_node_expression(state, *coordinates[index]);
        if (!lowered) {
            return false;
        }
        if (lowered->kind == ir::ExprKind::Literal &&
            !std::holds_alternative<std::int64_t>(lowered->literal) &&
            !std::holds_alternative<double>(lowered->literal)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "the `" + std::string(kKeys[index]) +
                          "` of `anchorPoint` is a number of window logical px",
                      span, kHint);
            return false;
        }
        node.props[std::string(kNames[index])] = std::move(lowered);
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
