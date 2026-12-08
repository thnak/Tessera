// SPDX-License-Identifier: MIT

// `<Overlay>` attributes (ADR-081, docs/specs/jsx-intrinsics-v1/elements-other.md section 4.2): the
// closed tokens and numeric ranges of its literal props, and the `anchor` ref.

#include "node_lowering_internal.hpp"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::compiler::lowering::internal {

// ADR-081: the closed tokens and numeric ranges of an `<Overlay>` literal prop. Other elements
// pass.
bool check_overlay_literal(NodeState& state, const ElementInfo& element, std::string_view name,
                           const ir::Expr& value, jsx::Span span) {
    if (element.row->tag != "Overlay") {
        return true;
    }
    // `gap={-1}` lowers to a unary minus over a literal (the prop is an expression since ADR-098),
    // so a negative number written out is still caught here rather than clamped at run time.
    if (name == "gap" && value.kind == ir::ExprKind::Unary && value.op == "-" &&
        value.operands.size() == 1 && value.operands[0] &&
        value.operands[0]->kind == ir::ExprKind::Literal &&
        (std::holds_alternative<std::int64_t>(value.operands[0]->literal) ||
         std::holds_alternative<double>(value.operands[0]->literal))) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`gap` of `<Overlay>` is a number of at least 0",
                  span);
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
    if (name == "focus") {
        return token_in({"content", "none"});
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
    if (name == "gap" || name == "priority") {
        const auto* whole = std::get_if<std::int64_t>(&value.literal);
        const auto* real = std::get_if<double>(&value.literal);
        const bool number = whole != nullptr || real != nullptr;
        const bool negative_gap = name == "gap" && ((whole != nullptr && *whole < 0) ||
                                                    (real != nullptr && !(*real >= 0.0)));
        if (!number || negative_gap || (name == "priority" && whole == nullptr)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      name == "gap" ? "`gap` of `<Overlay>` is a number of at least 0"
                                    : "`priority` of `<Overlay>` is an integer",
                      span);
            return false;
        }
        return true;
    }
    if (name == "dismissOnEscape" || name == "dismissOnOutside" || name == "persistent") {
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

} // namespace tessera::compiler::lowering::internal
