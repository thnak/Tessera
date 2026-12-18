// SPDX-License-Identifier: MIT

// ADR-140 sections 3.1 and 3.2 (#1797): the node fields of dynamic components (`componentExpr`,
// `spreadProps`) and dynamic children (`Dynamic` with `dynamic`).

#include "tessera/compiler/ir/node_kind_traits.hpp"
#include "validate_internal.hpp"

namespace tessera::compiler::ir {

void validate_node_function_shape(ValidationContext& context, const Node& node) {
    const bool component = node_kind_traits(node.kind).has_component;
    if (component && node.component.empty() && !node.component_expr) {
        context.report("TESSERA_IR_MALFORMED",
                       "a Component node needs `component` or `componentExpr`", node.source);
    }
    if (component && !node.component.empty() && context.component_ids.count(node.component) == 0) {
        context.report("TESSERA_IR_UNRESOLVED", "unresolved component `" + node.component + "`",
                       node.source);
    }
    if (!component && node.component_expr) {
        context.report("TESSERA_IR_MALFORMED", "only a Component node has `componentExpr`",
                       node.source);
    }
    if (node.dynamic_expr && node.kind != NodeKind::Dynamic) {
        context.report("TESSERA_IR_MALFORMED", "only a Dynamic node has `dynamic`", node.source);
    }
    if (node.kind == NodeKind::Dynamic && !node.dynamic_expr) {
        context.report("TESSERA_IR_MALFORMED", "a Dynamic node needs a `dynamic` expression",
                       node.source);
    }
    if (!node.spread_props.empty() && !component) {
        context.report("TESSERA_IR_MALFORMED", "only a Component node has `spreadProps`",
                       node.source);
    }
    if (node.kind == NodeKind::Dynamic &&
        (!node.children.empty() || !node.props.empty() || !node.style.empty() || node.text ||
         node.key || node.condition || node.loop || node.fallback || node.item_template)) {
        context.report("TESSERA_IR_MALFORMED", "a Dynamic node carries only `dynamic`",
                       node.source);
    }
}

void validate_node_function_exprs(ValidationContext& context, const ComponentScope& scope,
                                  const LocalNames& locals, const Node& node) {
    validate_expr(context, scope, locals, node.component_expr.get(), node.source);
    validate_expr(context, scope, locals, node.dynamic_expr.get(), node.source);
    for (const ExprPtr& spread : node.spread_props) {
        require_expr(context, scope, locals, spread.get(), node.source, "a spread prop");
    }
}

} // namespace tessera::compiler::ir
