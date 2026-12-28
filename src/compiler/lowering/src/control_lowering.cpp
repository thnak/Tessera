// SPDX-License-Identifier: MIT

// Slice 8: conditional children and `.map` list loops (docs/specs/jsx-subset-v1.md sections 10.4
// and 10.5, docs/specs/ir-v1.md sections 3 and 5, docs/design/jsx-ir-lowering.md section 2).
//
// A conditional child contributes one or two sibling nodes to the parent with complementary
// `condition` expressions; a `.map` child contributes the template node with a `loop` and the
// `key` expression of the element. Node ids are assigned in source order for every branch at
// lowering time, whether or not the branch is taken at run time (deterministic ids).

#include "expression_lowering_internal.hpp"
#include "node_lowering_internal.hpp"
#include "record_internal.hpp"
#include "spread_lowering.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

bool is_jsx(const jsx::Expr& expr) {
    return expr.kind == jsx::ExprKind::Jsx && expr.jsx != nullptr;
}

bool is_element(const jsx::Expr& expr) {
    return is_jsx(expr) && expr.jsx->kind == jsx::JsxKind::Element;
}

bool is_fragment(const jsx::Expr& expr) {
    return is_jsx(expr) && expr.jsx->kind == jsx::JsxKind::Fragment;
}

// `null` and the literal `false` render nothing (subset 10.4 and elements-basic.md section 0).
bool is_nothing(const jsx::Expr& expr) {
    if (expr.kind == jsx::ExprKind::Null) {
        return true;
    }
    return expr.kind == jsx::ExprKind::Boolean && !expr.boolean;
}

ir::ExprPtr negate(ir::ExprPtr value) {
    return ir::make_unary("!", std::move(value));
}

bool append_branch(NodeState& state, const jsx::Expr& branch, ir::ExprPtr condition,
                   std::vector<ir::Node>& nodes) {
    std::optional<ir::Node> node = make_node(state, *branch.jsx);
    if (!node) {
        return false;
    }
    node->condition = std::move(condition);
    nodes.push_back(std::move(*node));
    return true;
}

bool lower_and_conditional(NodeState& state, const jsx::Expr& expr, std::vector<ir::Node>& nodes) {
    if (expr.text != "&&") {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "conditional rendering supports `cond && <X/>` and `cond ? <X/> : <Y/>` only",
                  expr.span);
        return false;
    }
    if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
        fail_node(state, "TESSERA_IR_MALFORMED", "`&&` needs two operands", expr.span);
        return false;
    }
    const jsx::Expr& guarded = *expr.operands[1];
    if (!is_element(guarded)) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  is_fragment(guarded)
                      ? "a conditional branch must be one element, not a fragment (slice 8)"
                      : "the right side of `&&` must be one element",
                  guarded.span);
        return false;
    }
    ir::ExprPtr condition = lower_node_expression(state, *expr.operands[0]);
    if (!condition) {
        return false;
    }
    return append_branch(state, guarded, std::move(condition), nodes);
}

// One test on the way to a branch of chained conditionals, and the outcome that takes it.
struct Step {
    const jsx::Expr* test;
    bool holds;
};

// Whether some branch of a conditional renders an element, however deep it is chained.
bool renders_element(const jsx::Expr& expr) {
    if (is_jsx(expr)) {
        return true;
    }
    if (expr.kind == jsx::ExprKind::Conditional && expr.operands.size() == 3) {
        return (expr.operands[1] && renders_element(*expr.operands[1])) ||
               (expr.operands[2] && renders_element(*expr.operands[2]));
    }
    return expr.kind == jsx::ExprKind::Binary && expr.text == "&&" && expr.operands.size() == 2 &&
           expr.operands[1] && is_jsx(*expr.operands[1]);
}

// The branch of `a ? x : b ? y : z` becomes a sibling with the conjunction of its tests.
bool append_arm(NodeState& state, const jsx::Expr& arm, std::vector<Step>& path,
                std::vector<ir::Node>& nodes) {
    const auto descend = [&](const jsx::Expr& test, bool holds, const jsx::Expr& next) {
        path.push_back({&test, holds});
        const bool lowered = append_arm(state, next, path, nodes);
        path.pop_back();
        return lowered;
    };
    if (is_nothing(arm)) {
        return true;
    }
    const auto& operands = arm.operands;
    if (arm.kind == jsx::ExprKind::Conditional && operands.size() == 3 && operands[0] &&
        operands[1] && operands[2]) {
        return descend(*operands[0], true, *operands[1]) &&
               descend(*operands[0], false, *operands[2]);
    }
    if (arm.kind == jsx::ExprKind::Binary && arm.text == "&&" && operands.size() == 2 &&
        operands[0] && operands[1] && is_element(*operands[1])) {
        return descend(*operands[0], true, *operands[1]);
    }
    if (!is_element(arm)) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  is_fragment(arm)
                      ? "a conditional branch must be one element, not a fragment (slice 8)"
                      : "the other branch of a conditional child must be `null` or `false`",
                  arm.span);
        return false;
    }
    ir::ExprPtr condition;
    for (const Step& step : path) {
        ir::ExprPtr test = lower_node_expression(state, *step.test);
        if (!test) {
            return false;
        }
        if (!step.holds) {
            test = negate(std::move(test));
        }
        condition = condition ? ir::make_binary("&&", std::move(condition), std::move(test))
                              : std::move(test);
    }
    return append_branch(state, arm, std::move(condition), nodes);
}

bool lower_ternary(NodeState& state, const jsx::Expr& expr, std::vector<ir::Node>& nodes) {
    if (expr.operands.size() != 3 || !expr.operands[0] || !expr.operands[1] || !expr.operands[2]) {
        fail_node(state, "TESSERA_IR_MALFORMED", "a conditional needs three operands", expr.span);
        return false;
    }
    if (!renders_element(expr)) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a conditional child needs an element branch (slice 8)", expr.span);
        return false;
    }
    std::vector<Step> path;
    return append_arm(state, expr, path, nodes);
}

bool lower_loop(NodeState& state, const jsx::Expr& expr, std::vector<ir::Node>& nodes) {
    if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a list loop is written `list.map(callback)` with one callback", expr.span);
        return false;
    }
    const jsx::Expr& callee = *expr.operands[0];
    if (callee.kind != jsx::ExprKind::Member || callee.operands.size() != 1 ||
        !callee.operands[0]) {
        fail_node(state, "TESSERA_IR_MALFORMED", "a loop callee is a member call", expr.span);
        return false;
    }
    const jsx::Expr& callback = *expr.operands[1];
    if (callback.kind != jsx::ExprKind::Arrow) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`.map` takes an inline arrow callback (subset 10.5)", callback.span);
        return false;
    }
    if (callback.arrow_block_body) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "the `.map` callback body must be one element, not a block (subset 10.5)",
                  callback.span);
        return false;
    }
    if (callback.params.empty() || callback.params.size() > 2) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "the `.map` callback takes the item and an optional index (subset 10.5)",
                  callback.span);
        return false;
    }
    if (callback.operands.size() != 1 || !callback.operands[0]) {
        fail_node(state, "TESSERA_IR_MALFORMED", "the `.map` callback has no body", callback.span);
        return false;
    }
    const jsx::Expr& body = *callback.operands[0];
    if (!is_element(body)) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  is_fragment(body)
                      ? "a `.map` callback must return one element, not a fragment (slice 8)"
                      : "a `.map` callback must return one element",
                  body.span);
        return false;
    }
    if (state.loop_depth >= 2) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "nested list loops deeper than 2 are not supported (ir-v1 section 5)", expr.span);
        return false;
    }
    // The source is the receiver of `.map`. It must be a list name, or a `filter`/`slice`/`sort`
    // chain over one (ADR-066 items 3 and 1, issue #1625, subset 10.5); anything else is rejected
    // loudly.
    ir::ExprPtr source = lower_node_expression(state, *callee.operands[0]);
    if (!source) {
        return false;
    }
    source = wrap_map_loop_source(*callee.operands[0], std::move(source), state.names);
    if (!ir::is_list_source(*source)) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a list loop source must be a list name or a derived list (a `filter`/`slice`/"
                  "`sort`/`map` chain, a spread, a Set or `Object.keys`) of one (subset 10.5)",
                  callee.operands[0]->span);
        return false;
    }
    // The template sees the item (and index) as locals; they shadow outer names (decision 8).
    // The item's declared type comes from the list source, so a spread of it knows the record.
    std::string list_type = static_type(node_expression_context(state), *source);
    if (list_type.empty() && (callee.operands[0]->kind == jsx::ExprKind::Identifier ||
                              callee.operands[0]->kind == jsx::ExprKind::Member)) {
        if (const std::optional<std::string> declared =
                declared_reference_type(state, reference_chain(*callee.operands[0]))) {
            list_type = *declared;
        }
    }
    const std::optional<std::string_view> item_type = list_element_of(list_type);
    const std::size_t mark = state.names.local_count();
    if (item_type) {
        state.names.add_local(callback.params[0], std::string(*item_type));
    } else {
        state.names.add_local(callback.params[0]);
    }
    if (callback.params.size() == 2) {
        state.names.add_local(callback.params[1], "int");
    }
    ++state.loop_depth;
    std::optional<ir::Node> template_node = make_node(state, *body.jsx);
    --state.loop_depth;
    state.names.truncate_locals(mark);
    if (!template_node) {
        return false;
    }
    if (!template_node->key) {
        // ir-v1 section 5 and section 3.5: a list template (an eager loop or a virtual item
        // template) without a key is TESSERA_IR_LIST_KEY.
        fail_node(state, "TESSERA_IR_LIST_KEY",
                  "the root element of a `.map` callback needs `key={...}` (subset 10.5)",
                  body.jsx->span);
        return false;
    }
    ir::Loop loop;
    loop.item = callback.params[0];
    loop.index = callback.params.size() == 2 ? callback.params[1] : "";
    loop.source = std::move(source);
    // ADR-087 amendment 1: a top-level list is a windowing candidate; the parent's `windowing`
    // attribute and the project-wide eligibility pass (windowing.cpp) decide whether it stays one.
    loop.windowing = state.loop_depth == 0 ? "auto" : "";
    template_node->loop = std::move(loop);
    nodes.push_back(std::move(*template_node));
    return true;
}

} // namespace

ControlKind classify_control(const jsx::Expr& expr) {
    if (expr.kind == jsx::ExprKind::Conditional) {
        if (expr.operands.size() != 3) {
            return ControlKind::Conditional; // reported as malformed by the lowering
        }
        const bool has_jsx = (expr.operands[1] && renders_element(*expr.operands[1])) ||
                             (expr.operands[2] && renders_element(*expr.operands[2]));
        return has_jsx ? ControlKind::Conditional : ControlKind::None;
    }
    if (expr.kind == jsx::ExprKind::Binary && (expr.text == "&&" || expr.text == "||") &&
        expr.operands.size() == 2 && expr.operands[1] && is_jsx(*expr.operands[1])) {
        return ControlKind::Conditional;
    }
    if (expr.kind == jsx::ExprKind::Call && !expr.operands.empty() && expr.operands[0] &&
        expr.operands[0]->kind == jsx::ExprKind::Member && expr.operands[0]->text == "map" &&
        expr.operands.size() == 2 && expr.operands[1] &&
        expr.operands[1]->kind == jsx::ExprKind::Arrow && !expr.operands[1]->arrow_block_body &&
        expr.operands[1]->operands.size() == 1 && expr.operands[1]->operands[0] &&
        is_element(*expr.operands[1]->operands[0])) {
        // Issue #1533: a `.map` whose callback returns a JSX element is the render loop; a pure
        // value body is the `listMap` value form and classifies as no control node, so it lowers
        // as an ordinary expression wherever a value is expected.
        return ControlKind::Loop;
    }
    return ControlKind::None;
}

bool lower_control_child(NodeState& state, const jsx::Expr& expr, std::vector<ir::Node>& nodes) {
    if (expr.kind == jsx::ExprKind::Conditional) {
        return lower_ternary(state, expr, nodes);
    }
    if (expr.kind == jsx::ExprKind::Binary) {
        return lower_and_conditional(state, expr, nodes);
    }
    return lower_loop(state, expr, nodes);
}

} // namespace tessera::compiler::lowering::internal
