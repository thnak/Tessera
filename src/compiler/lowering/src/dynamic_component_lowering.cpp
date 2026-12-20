// SPDX-License-Identifier: MIT

// ADR-140 section 3.2 (#1797): dynamic component lowering (`<C />` where `C` is a value computed
// at run time, and the tagged component node it produces). This lives apart from the static tag
// resolution and node assembly because both are at the file-size limit.

#include "node_lowering_internal.hpp"

#include <optional>
#include <string>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kFunctionValue = "TESSERA_JSX_SUBSET_FUNCTION_VALUE";

} // namespace

std::optional<ElementInfo> resolve_dynamic_element(NodeState& state, const jsx::JsxNode& element,
                                                   bool& dynamic) {
    dynamic = false;
    // JSX's own convention separates the two cases: a lowercase tag is an intrinsic element, never
    // a value, so a local binding named `label` (a prop, say) must not turn `<label>` into a
    // dynamic component. A component reference is component-shaped: an uppercase initial or a
    // dotted path (issue #542, `label htmlFor`).
    const bool component_shaped =
        !element.tag.empty() && ((element.tag[0] >= 'A' && element.tag[0] <= 'Z') ||
                                 element.tag.find('.') != std::string::npos);
    if (!component_shaped) {
        return std::nullopt;
    }
    dynamic = state.names.local_binding(element.tag).has_value() ||
              state.names.resolve(element.tag).has_value();
    if (!dynamic) {
        for (const FunctionBinding& function : state.context.functions) {
            if (function.name == element.tag && function.body != nullptr) {
                dynamic = true;
                break;
            }
        }
    }
    if (!dynamic) {
        return std::nullopt;
    }
    if (state.context.tier != jsx::Tier::Interpreted) {
        fail_node(state, kFunctionValue,
                  "a dynamic component `<" + element.tag +
                      ">` is a dynamic feature and is interpreted tier only",
                  element.tag_span,
                  "compile the unit for the interpreted tier (ADR-140), or use a fixed tag");
        return std::nullopt;
    }
    ElementInfo info;
    info.kind = ir::NodeKind::Component;
    info.is_component = true;
    info.dynamic_tag = element.tag;
    return info;
}

std::optional<bool> lower_dynamic_component_spread(NodeState& state, const ElementInfo& info,
                                                   const jsx::JsxAttribute& attribute,
                                                   ir::Node& node) {
    if (info.dynamic_tag.empty() || !attribute.expr ||
        attribute.expr->kind == jsx::ExprKind::Object) {
        return std::nullopt;
    }
    ir::ExprPtr spread = lower_node_expression(state, *attribute.expr);
    if (!spread) {
        return false;
    }
    node.spread_props.push_back(std::move(spread));
    return true;
}

bool is_interpreted_function_prop(const NodeState& state, std::string_view name,
                                  const jsx::Expr& value) {
    return state.context.tier == jsx::Tier::Interpreted && value.kind == jsx::ExprKind::Arrow &&
           !is_event_name(name);
}

bool assign_component_target(NodeState& state, const jsx::JsxNode& element, const ElementInfo& info,
                             ir::Node& node) {
    if (info.dynamic_tag.empty()) {
        node.component = info.component_id;
        node.lazy = info.lazy;
        return true;
    }
    jsx::Expr tag;
    tag.kind = jsx::ExprKind::Identifier;
    tag.span = element.tag_span;
    tag.height = 1;
    tag.text = info.dynamic_tag;
    node.component_expr = lower_node_expression(state, tag);
    return node.component_expr != nullptr;
}

} // namespace tessera::compiler::lowering::internal
