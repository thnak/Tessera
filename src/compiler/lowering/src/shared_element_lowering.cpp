// SPDX-License-Identifier: MIT

// ADR-139 / element-transitions-v1 section 4.1: `SharedElement` is library sugar for a `View`
// that sets `view-transition-name` from `name` and adds the part `shared`; `viewTransitionName`
// on an intrinsic element lowers to an inline `view-transition-name` declaration.

#include "node_lowering_internal.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

bool is_string_literal(const jsx::JsxAttribute& attribute) {
    return attribute.kind == jsx::JsxAttrKind::String ||
           (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr != nullptr &&
            attribute.expr->kind == jsx::ExprKind::String);
}

std::string attribute_text(const jsx::JsxAttribute& attribute) {
    if (attribute.kind == jsx::JsxAttrKind::String) {
        return attribute.string_value;
    }
    return attribute.expr->text;
}

bool style_object_sets_view_transition_name(const jsx::JsxAttribute& attribute) {
    if (attribute.kind != jsx::JsxAttrKind::Expression || attribute.expr == nullptr ||
        attribute.expr->kind != jsx::ExprKind::Object) {
        return false;
    }
    for (const jsx::ObjectProperty& property : attribute.expr->properties) {
        if (property.key == "viewTransitionName" || property.key == "view-transition-name") {
            return true;
        }
    }
    return false;
}

} // namespace

bool has_view_transition_name_conflict(const jsx::JsxNode& element) {
    bool has_attribute = false;
    bool has_style_key = false;
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.name == "viewTransitionName") {
            has_attribute = true;
        }
        if (attribute.name == "style" && style_object_sets_view_transition_name(attribute)) {
            has_style_key = true;
        }
    }
    return has_attribute && has_style_key;
}

bool is_shared_element_tag(const NodeState& state, const jsx::JsxNode& element) {
    if (element.kind != jsx::JsxKind::Element || element.tag != "SharedElement") {
        return false;
    }
    for (const ComponentRef& reference : state.context.component_refs) {
        if (reference.name == element.tag) {
            return false; // a component of the same name shadows the sugar
        }
    }
    return true;
}

bool lower_view_transition_name(NodeState& state, const ElementInfo& element,
                                const jsx::JsxAttribute& attribute, ir::Node& node) {
    if (element.row == nullptr || !element.row->accepts_style) {
        fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                  "`viewTransitionName` is not accepted on `<" +
                      std::string(element.row != nullptr ? element.row->tag : "element") + ">`",
                  attribute.span);
        return false;
    }
    if (node.style.find("view-transition-name") != node.style.end()) {
        fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                  "`viewTransitionName` conflicts with `style.viewTransitionName`", attribute.span,
                  "keep one: the attribute or `style={{ viewTransitionName: ... }}`");
        return false;
    }
    if (attribute.kind == jsx::JsxAttrKind::String) {
        node.style["view-transition-name"] = ir::make_literal(attribute.string_value);
        return true;
    }
    if (attribute.kind != jsx::JsxAttrKind::Expression || attribute.expr == nullptr) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`viewTransitionName` takes a string or string expression", attribute.span);
        return false;
    }
    if (attribute.expr->kind == jsx::ExprKind::Boolean ||
        attribute.expr->kind == jsx::ExprKind::Number) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`viewTransitionName` takes a string or string expression", attribute.span);
        return false;
    }
    ir::ExprPtr lowered = lower_node_expression(state, *attribute.expr);
    if (!lowered) {
        return false;
    }
    node.style["view-transition-name"] = std::move(lowered);
    return true;
}

bool lower_view_transition_name_expr(NodeState& state, const ElementInfo& element,
                                     std::string_view name, const jsx::Expr& value, jsx::Span span,
                                     ir::Node& node) {
    if (element.row == nullptr || !element.row->accepts_style) {
        fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                  "`" + std::string(name) + "` is not accepted on `<" +
                      std::string(element.row != nullptr ? element.row->tag : "element") + ">`",
                  span);
        return false;
    }
    if (node.style.find("view-transition-name") != node.style.end()) {
        fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                  "`" + std::string(name) + "` conflicts with `style.viewTransitionName`", span,
                  "keep one: the attribute or `style={{ viewTransitionName: ... }}`");
        return false;
    }
    if (value.kind == jsx::ExprKind::Boolean || value.kind == jsx::ExprKind::Number) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + std::string(name) + "` takes a string or string expression", span);
        return false;
    }
    ir::ExprPtr lowered = lower_node_expression(state, value);
    if (!lowered) {
        return false;
    }
    node.style["view-transition-name"] = std::move(lowered);
    return true;
}

std::optional<ir::Node> lower_shared_element(NodeState& state, const jsx::JsxNode& element) {
    jsx::JsxNode view_element;
    view_element.kind = jsx::JsxKind::Element;
    view_element.tag = "View";
    view_element.span = element.span;
    view_element.tag_span = element.tag_span;
    std::optional<ElementInfo> info = resolve_element(state, view_element);
    if (!info) {
        return std::nullopt;
    }
    ir::Node node;
    node.kind = info->kind;
    node.id = next_node_id(state);
    node.source = to_source_span(state.context.source_map, element.span, state.context.file);

    bool has_name = false;
    std::optional<std::string> explicit_part;
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.name == "name") {
            if (attribute.kind == jsx::JsxAttrKind::Spread) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "a spread attribute cannot set `name` of `<SharedElement>`",
                          attribute.span);
                return std::nullopt;
            }
            if (has_name) {
                fail_node(state, "TESSERA_IR_MALFORMED", "`name` is written twice", attribute.span);
                return std::nullopt;
            }
            has_name = true;
            ir::ExprPtr value;
            if (attribute.kind == jsx::JsxAttrKind::String) {
                value = ir::make_literal(attribute.string_value);
            } else if (attribute.kind == jsx::JsxAttrKind::Expression &&
                       attribute.expr != nullptr) {
                if (attribute.expr->kind == jsx::ExprKind::Boolean ||
                    attribute.expr->kind == jsx::ExprKind::Number) {
                    fail_node(state, "TESSERA_IR_UNSUPPORTED",
                              "`name` of `<SharedElement>` takes a string or string expression",
                              attribute.span);
                    return std::nullopt;
                }
                value = lower_node_expression(state, *attribute.expr);
                if (!value) {
                    return std::nullopt;
                }
            } else {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "`<SharedElement>` needs `name` as a string or string expression",
                          attribute.span);
                return std::nullopt;
            }
            node.style["view-transition-name"] = std::move(value);
            continue;
        }
        if (attribute.name == "part") {
            if (!is_string_literal(attribute)) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "`part` of `<SharedElement>` must be a string literal", attribute.span);
                return std::nullopt;
            }
            explicit_part = attribute_text(attribute);
            continue;
        }
        if (style_object_sets_view_transition_name(attribute)) {
            fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                      "`name` of `<SharedElement>` conflicts with `style.viewTransitionName`",
                      attribute.span,
                      "keep one: `name={...}` or `style={{ viewTransitionName: ... }}`");
            return std::nullopt;
        }
        if (!lower_box_attribute(state, *info, attribute, node, element.tag_span)) {
            return std::nullopt;
        }
    }
    if (!has_name) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`<SharedElement>` needs a `name`",
                  element.tag_span, "write `<SharedElement name={...}>`");
        return std::nullopt;
    }
    node.props["part"] =
        ir::make_literal(explicit_part ? "shared " + *explicit_part : std::string("shared"));
    if (!lower_children(state, element, *info, node)) {
        return std::nullopt;
    }
    return node;
}

} // namespace tessera::compiler::lowering::internal
