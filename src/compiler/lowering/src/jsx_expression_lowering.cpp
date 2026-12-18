// SPDX-License-Identifier: MIT

// ADR-140 sections 3.1 and 3.2 (#1797): a JSX element as a first-class value. A render prop's
// result, a function component's returned element or an HOC body is lowered through the same node
// rules the component tree uses, into an IR `element` expression carrying the node template. The
// evaluator snapshots the scope when that expression runs, so the template builds in the render
// that created it.

#include "expression_lowering_internal.hpp"
#include "node_lowering_internal.hpp"

#include <memory>
#include <optional>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kUnsupported = "TESSERA_IR_UNSUPPORTED";
constexpr std::string_view kMalformed = "TESSERA_IR_MALFORMED";

void propagate_node_error(LoweringState& state, NodeState& node_state) {
    if (!state.error && node_state.error) {
        state.error = node_state.error;
    }
}

} // namespace

ir::ExprPtr lower_jsx_expression(LoweringState& state, const jsx::Expr& expr) {
    if (state.context.tier != jsx::Tier::Interpreted) {
        fail(state, "TESSERA_JSX_SUBSET_FUNCTION_VALUE",
             "a JSX element as a value is a dynamic feature and is interpreted tier only",
             expr.span, "compile the unit for the interpreted tier (ADR-140)");
        return nullptr;
    }
    if (expr.jsx == nullptr) {
        fail(state, kMalformed, "a JSX expression has no element", expr.span);
        return nullptr;
    }
    NodeState* node_state = state.node_state;
    if (node_state == nullptr) {
        fail(state, kUnsupported, "a JSX element value needs the component's node-lowering context",
             expr.span);
        return nullptr;
    }
    std::shared_ptr<ir::Node> node;
    if (expr.jsx->kind == jsx::JsxKind::Fragment) {
        node = std::make_shared<ir::Node>();
        node->kind = ir::NodeKind::Fragment;
        node->id = next_node_id(*node_state);
        node->source = to_source_span(node_state->context.source_map, expr.jsx->span,
                                      node_state->context.file);
        if (!lower_slot_children(*node_state, *expr.jsx, *node)) {
            propagate_node_error(state, *node_state);
            return nullptr;
        }
    } else if (expr.jsx->kind == jsx::JsxKind::Element) {
        std::optional<ir::Node> lowered = make_node(*node_state, *expr.jsx);
        if (!lowered) {
            propagate_node_error(state, *node_state);
            if (!state.error) {
                fail(state, kMalformed, "the JSX element value produced no node", expr.span);
            }
            return nullptr;
        }
        node = std::make_shared<ir::Node>(std::move(*lowered));
    } else {
        fail(state, kMalformed, "a JSX text node cannot stand as an element value", expr.span);
        return nullptr;
    }
    return ir::make_element(std::move(node));
}

} // namespace tessera::compiler::lowering::internal
