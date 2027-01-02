// SPDX-License-Identifier: MIT

// JSX attributes of slice 7 (docs/specs/jsx-subset-v1.md section 10.2): string, expression and flag
// values, spread of an object literal, `key`, `ref`, `className`, `style`, `automationId` and the
// intrinsic prop and event vocabulary of the shared schema table.

#include "node_attribute_checks.hpp"
#include "node_lowering_internal.hpp"
#include "spread_lowering.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::lowering::internal {
namespace {

bool is_literal(const jsx::Expr& expr) {
    return expr.kind == jsx::ExprKind::Number || expr.kind == jsx::ExprKind::String ||
           expr.kind == jsx::ExprKind::Boolean;
}

void put_prop(ir::Node& node, std::string_view name, ir::ExprPtr value) {
    node.props[std::string(name)] = std::move(value);
}

// Q21 (issue #1861): rejected React-only event names carry the mechanical replacement when the
// element has one. `onMouse*` maps to the pointer event family (`onMouseDown` -> `onPointerDown`)
// and `onInput` to `onChange`; a name with no same-purpose event on this element gets no hint.
std::string unknown_event_suggestion(const ElementInfo& element, std::string_view name) {
    if (element.row == nullptr) {
        return {};
    }
    std::string candidate;
    if (name == "onInput") {
        candidate = "onChange";
    } else if (name.size() > 7 && name.starts_with("onMouse")) {
        candidate = "onPointer" + std::string(name.substr(7));
    }
    if (candidate.empty()) {
        return {};
    }
    for (const schema::EventRow& event : element.row->events) {
        if (event.name == candidate) {
            return "write `" + candidate + "`";
        }
    }
    return {};
}

bool lower_ref(NodeState& state, const ElementInfo& element, const jsx::Expr& value, jsx::Span span,
               ir::Node& node) {
    if (element.row->ref_type.empty()) {
        fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                  "`ref` is not accepted on `<" + std::string(element.row->tag) + ">`", span);
        return false;
    }
    if (value.kind != jsx::ExprKind::Identifier) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`ref` must name a `useRef`", span,
                  "write `ref={r}` with `const r = useRef<T>(null)`");
        return false;
    }
    if (state.hooks.find_ref(value.text) == nullptr) {
        fail_node(state, "TESSERA_IR_UNRESOLVED",
                  "`" + value.text + "` is not a `useRef` of this component", span);
        return false;
    }
    return state.hooks.set_ref_target(value.text, node.id);
}

// `tabIndex`: `{0}`, `{-1}` or an int expression (#226). A positive literal has no V1 spelling.
bool apply_tab_index(NodeState& state, const jsx::Expr& value, jsx::Span span, ir::Node& node) {
    std::optional<std::int64_t> parsed;
    if (value.kind == jsx::ExprKind::Number && value.number == 0.0) {
        parsed = 0;
    } else if (value.kind == jsx::ExprKind::Unary && value.text == "-" &&
               value.operands.size() == 1 && value.operands[0] &&
               value.operands[0]->kind == jsx::ExprKind::Number &&
               value.operands[0]->number == 1.0) {
        parsed = -1;
    }
    if (!parsed && value.kind != jsx::ExprKind::Number && value.kind != jsx::ExprKind::String &&
        !(value.kind == jsx::ExprKind::Unary && value.text == "-")) {
        ir::ExprPtr lowered = lower_node_expression(state, value);
        if (!lowered) {
            return false;
        }
        put_prop(node, "tabIndex", std::move(lowered));
        return true;
    }
    if (!parsed) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "a `tabIndex` literal is `0` or `-1`", span,
                  "write `tabIndex={0}` to join the Tab order or `tabIndex={-1}` for programmatic "
                  "focus only");
        return false;
    }
    put_prop(node, "tabIndex", ir::make_literal(*parsed));
    return true;
}

bool valid_focus_group_axis(std::string_view axis) {
    return axis == "horizontal" || axis == "vertical" || axis == "both" || axis == "grid";
}

// A normal prop value: the schema value class decides whether a literal is required, and the rest
// is a lowered expression (types are checked by slice 4).
bool apply_prop_value(NodeState& state, const ElementInfo& element, const schema::PropRow& prop,
                      const jsx::Expr& value, jsx::Span span, ir::Node& node) {
    if (prop.name == "tabIndex") {
        return apply_tab_index(state, value, span, node);
    }
    if (prop.name == "sources") {
        return try_apply_sources(state, value, span, node);
    }
    switch (prop.value) {
    case schema::ValueKind::Literal:
        if (!is_literal(value)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`" + std::string(prop.name) + "` accepts a literal only", span);
            return false;
        }
        break;
    case schema::ValueKind::Expression:
        break;
    case schema::ValueKind::Handler:
    case schema::ValueKind::Element:
    case schema::ValueKind::Name:
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + std::string(prop.name) + "` has no plain expression form", span);
        return false;
    }
    ir::ExprPtr lowered = lower_node_expression(state, value);
    if (!lowered) {
        return false;
    }
    // An Overlay's `side`/`align`/`gap`/dismissal flags are expressions since ADR-100; a literal
    // one still gets the closed-token check, and any other element passes.
    if ((prop.value == schema::ValueKind::Literal || element.row->tag == "Overlay") &&
        !check_overlay_literal(state, element, prop.name, *lowered, span)) {
        return false;
    }
    if (prop.name == "focusGroup" && lowered->kind == ir::ExprKind::Literal) {
        const auto* axis = std::get_if<std::string>(&lowered->literal);
        if (axis == nullptr || !valid_focus_group_axis(*axis)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`focusGroup` is \"horizontal\", \"vertical\", \"both\" or \"grid\"", span);
            return false;
        }
    }
    put_prop(node, prop.name, std::move(lowered));
    return true;
}

bool is_string_literal(const ir::Expr& expr) {
    return expr.kind == ir::ExprKind::Literal && std::holds_alternative<std::string>(expr.literal);
}

bool apply_expression_attribute(NodeState& state, const ElementInfo& element, std::string_view name,
                                const jsx::Expr& value, jsx::Span span, ir::Node& node) {
    if (classify_control(value) != ControlKind::None) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a conditional or list loop cannot be an attribute value (slice 8)", span);
        return false;
    }
    // Issue #1327: `anchorPoint={{ x, y }}` is one TSX prop over the two schema rows
    // `anchorPointX`/`anchorPointY`, and neither row is named `anchorPoint`, so the resolver
    // would return UnknownProp before the ElementProp arm below could intercept it. Intercept
    // here, before resolving, like `sources` is intercepted in apply_prop_value.
    if (element.row->tag == "Overlay" && name == "anchorPoint") {
        return lower_overlay_anchor_point(state, value, span, node);
    }
    if (name == "viewTransitionName") {
        return lower_view_transition_name_expr(state, element, name, value, span, node);
    }
    const AttributeInfo info = resolve_attribute(element, name);
    switch (info.kind) {
    case AttributeInfo::Kind::Event:
        return lower_event_value(state, element, *info.event, value, span, node);
    case AttributeInfo::Kind::Key: {
        ir::ExprPtr key = lower_node_expression(state, value);
        if (!key) {
            return false;
        }
        node.key = std::move(key);
        return true;
    }
    case AttributeInfo::Kind::Ref:
        return lower_ref(state, element, value, span, node);
    case AttributeInfo::Kind::ClassName: {
        if (!element.row->accepts_class_name) {
            fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                      "`className` is not accepted on `<" + std::string(element.row->tag) + ">`",
                      span);
            return false;
        }
        // Issue #463: a `styles.<class>` read folds to its scoped name before the ordinary
        // expression rules see it (an expression with no CSS module reference passes through).
        CssModuleClass css = resolve_css_module_class(state, value);
        if (css.kind == CssModuleClass::Kind::Error) {
            return false;
        }
        if (css.kind == CssModuleClass::Kind::Resolved) {
            put_prop(node, "className", ir::make_literal(std::move(css.text)));
            return true;
        }
        if (css.kind == CssModuleClass::Kind::Expression) {
            put_prop(node, "className", std::move(css.expression));
            return true;
        }
        ir::ExprPtr lowered = lower_node_expression(state, value);
        if (!lowered) {
            return false;
        }
        put_prop(node, "className", std::move(lowered));
        return true;
    }
    case AttributeInfo::Kind::Style:
        if (!element.row->accepts_style) {
            fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                      "`style` is not accepted on `<" + std::string(element.row->tag) + ">`", span);
            return false;
        }
        return lower_style(state, value, node);
    case AttributeInfo::Kind::AutomationId:
        if (value.kind != jsx::ExprKind::String) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "`automationId` must be a string literal",
                      span);
            return false;
        }
        node.automation_id = value.text;
        return true;
    case AttributeInfo::Kind::CommonProp:
        return apply_prop_value(state, element, *info.prop, value, span, node);
    case AttributeInfo::Kind::ElementProp:
        if (info.prop->value == schema::ValueKind::Name && element.row->tag == "Overlay" &&
            info.prop->name == "focusScope") {
            return lower_overlay_focus_scope(state, value, span, node);
        }
        if (info.prop->value == schema::ValueKind::Name && element.row->tag == "Overlay") {
            return lower_overlay_anchor(state, value, span, node);
        }
        if (info.prop->value != schema::ValueKind::Element) {
            return apply_prop_value(state, element, *info.prop, value, span, node);
        }
        // The one element-valued attribute in V1 is the `fallback` of ErrorBoundary and Suspense,
        // which has its own IR node field (`Node::fallback`).
        if ((element.row->tag != "ErrorBoundary" && element.row->tag != "Suspense") ||
            info.prop->name != "fallback") {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`" + std::string(info.prop->name) + "` has no IR field", span);
            return false;
        }
        if (value.kind != jsx::ExprKind::Jsx || !value.jsx) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "`fallback` needs an element value", span,
                      "write `fallback={<View />}`");
            return false;
        }
        if (value.jsx->kind != jsx::JsxKind::Element) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`fallback` must be one element, not a fragment", value.jsx->span);
            return false;
        }
        if (std::optional<ir::Node> fallback = make_node(state, *value.jsx); fallback) {
            node.fallback = std::make_unique<ir::Node>(std::move(*fallback));
            return true;
        }
        return false;
    case AttributeInfo::Kind::UnknownEvent:
        fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                  "`" + std::string(name) + "` is not an event of `<" +
                      std::string(element.row->tag) + ">`",
                  span, unknown_event_suggestion(element, name));
        return false;
    case AttributeInfo::Kind::UnknownProp:
        break;
    }
    fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
              "`" + std::string(name) + "` is not a prop of `<" + std::string(element.row->tag) +
                  ">`",
              span);
    return false;
}

bool apply_literal_attribute(NodeState& state, const ElementInfo& element, std::string_view name,
                             ir::ExprPtr value, jsx::Span span, ir::Node& node) {
    // A bare/string `anchorPoint` has no literal form; reject it here with the object-literal
    // hint instead of the resolver's "not a prop" (issue #1327).
    if (element.row->tag == "Overlay" && name == "anchorPoint") {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`anchorPoint` of `<Overlay>` is an object literal `{ x, y }`", span,
                  "write `anchorPoint={{ x: menuX, y: menuY }}`");
        return false;
    }
    const AttributeInfo info = resolve_attribute(element, name);
    switch (info.kind) {
    case AttributeInfo::Kind::Event:
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "an event value must be a handler (subset 9)",
                  span);
        return false;
    case AttributeInfo::Kind::Key:
        node.key = std::move(value);
        return true;
    case AttributeInfo::Kind::Ref:
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`ref` needs a `useRef` name", span);
        return false;
    case AttributeInfo::Kind::ClassName:
        if (!element.row->accepts_class_name) {
            fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                      "`className` is not accepted on `<" + std::string(element.row->tag) + ">`",
                      span);
            return false;
        }
        put_prop(node, "className", std::move(value));
        return true;
    case AttributeInfo::Kind::Style:
        if (!element.row->accepts_style) {
            fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                      "`style` is not accepted on `<" + std::string(element.row->tag) + ">`", span);
            return false;
        }
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`style` needs an object literal", span);
        return false;
    case AttributeInfo::Kind::AutomationId:
        if (!is_string_literal(*value)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "`automationId` must be a string literal",
                      span);
            return false;
        }
        node.automation_id = std::get<std::string>(value->literal);
        return true;
    case AttributeInfo::Kind::CommonProp:
        put_prop(node, info.prop->name, std::move(value));
        return true;
    case AttributeInfo::Kind::ElementProp:
        if (info.prop->value == schema::ValueKind::Element ||
            info.prop->value == schema::ValueKind::Handler ||
            info.prop->value == schema::ValueKind::Name) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`" + std::string(info.prop->name) + "` has no literal form", span);
            return false;
        }
        if (info.prop->name == "tabIndex") {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "a `tabIndex` literal is `0` or `-1`", span,
                      "write `tabIndex={0}` or `tabIndex={-1}`");
            return false;
        }
        if (info.prop->name == "autoFocus" && !std::holds_alternative<bool>(value->literal)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "`autoFocus` is a boolean flag", span,
                      "write `autoFocus` or `autoFocus={true}`");
            return false;
        }
        if ((info.prop->name == "focusTrap" || info.prop->name == "typeahead") &&
            !std::holds_alternative<bool>(value->literal)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`" + std::string(info.prop->name) + "` is a boolean flag", span,
                      "write the bare attribute or `{true}`");
            return false;
        }
        if (info.prop->name == "focusGroup") {
            const auto* axis = std::get_if<std::string>(&value->literal);
            if (axis == nullptr || !valid_focus_group_axis(*axis)) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "`focusGroup` is \"horizontal\", \"vertical\", \"both\" or "
                          "\"grid\"",
                          span);
                return false;
            }
        }
        if (!check_overlay_literal(state, element, info.prop->name, *value, span)) {
            return false;
        }
        put_prop(node, info.prop->name, std::move(value));
        return true;
    case AttributeInfo::Kind::UnknownEvent:
        fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                  "`" + std::string(name) + "` is not an event of `<" +
                      std::string(element.row->tag) + ">`",
                  span, unknown_event_suggestion(element, name));
        return false;
    case AttributeInfo::Kind::UnknownProp:
        break;
    }
    fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
              "`" + std::string(name) + "` is not a prop of `<" + std::string(element.row->tag) +
                  ">`",
              span);
    return false;
}

// `{...expr}`: the helper expands an object literal, the props parameter or a record reference
// into fields, each applied like a written attribute (issue #1884).
bool lower_spread(NodeState& state, const ElementInfo& element, const jsx::JsxAttribute& attribute,
                  ir::Node& node) {
    return expand_spread_fields(
        state, attribute, [&](std::string_view field, const jsx::Expr& value, jsx::Span span) {
            return apply_expression_attribute(state, element, field, value, span, node);
        });
}

bool lower_attribute(NodeState& state, const ElementInfo& element,
                     const jsx::JsxAttribute& attribute, ir::Node& node) {
    // Issue #1140 item 1: a bare text input's form attributes reach here only unpaired (the pair
    // synthesis consumes them in node_native_field.cpp). They keep their named rejection, now
    // pointing at the pair, instead of the generic unknown-prop error.
    if (element.alias_tag == "input" && (attribute.name == "name" || attribute.name == "required" ||
                                         attribute.name == "pattern" || attribute.name == "form")) {
        if (state.native_field_widget && attribute.name != "form") {
            return true; // ride the synthesized Field props (node_native_field.cpp)
        }
        return native_field_attribute(state, attribute, state.form_depth > 0);
    }
    if (attribute.name == "windowing") {
        return true; // read after the children are lowered (apply_windowing_attribute)
    }
    if (attribute.name == "viewTransitionName") {
        return lower_view_transition_name(state, element, attribute, node);
    }
    if (attribute.kind != jsx::JsxAttrKind::Spread) {
        if (const std::optional<bool> handled =
                lower_alias_attribute(state, element, attribute, node);
            handled) {
            return *handled;
        }
    }
    switch (attribute.kind) {
    case jsx::JsxAttrKind::Spread:
        return lower_spread(state, element, attribute, node);
    case jsx::JsxAttrKind::Flag:
        return apply_literal_attribute(state, element, attribute.name, ir::make_literal(true),
                                       attribute.span, node);
    case jsx::JsxAttrKind::String:
        return apply_literal_attribute(state, element, attribute.name,
                                       ir::make_literal(attribute.string_value), attribute.span,
                                       node);
    case jsx::JsxAttrKind::Expression:
        if (!attribute.expr) {
            fail_node(state, "TESSERA_IR_MALFORMED", "an attribute has no expression",
                      attribute.span);
            return false;
        }
        return apply_expression_attribute(state, element, attribute.name, *attribute.expr,
                                          attribute.span, node);
    }
    fail_node(state, "TESSERA_IR_MALFORMED", "unknown attribute kind", attribute.span);
    return false;
}

} // namespace

bool lower_box_attribute(NodeState& state, const ElementInfo& element,
                         const jsx::JsxAttribute& attribute, ir::Node& node) {
    return lower_attribute(state, element, attribute, node);
}

bool lower_attributes(NodeState& state, const jsx::JsxNode& element, const ElementInfo& info,
                      ir::Node& node) {
    if (has_view_transition_name_conflict(element)) {
        fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                  "`viewTransitionName` conflicts with `style.viewTransitionName`", element.span,
                  "keep one: the attribute or `style={{ viewTransitionName: ... }}`");
        return false;
    }
    if (!check_button_click_owner(state, element, info)) {
        return false;
    }
    if (info.kind == ir::NodeKind::Overlay) {
        if (state.loop_depth > 0) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "an `<Overlay>` is not written inside a `.map` list template (the host owns "
                      "one content root per entry)",
                      element.span, "move the overlay out of the list and open it by state");
            return false;
        }
        if (!state.has_overlay) {
            state.overlay_span = element.span;
        }
        state.has_overlay = true;
    }
    // Lengths that become style go last, after any `style` object (see is_length_attribute).
    for (const bool lengths : {false, true}) {
        for (const jsx::JsxAttribute& attribute : element.attributes) {
            if (is_length_attribute(info, attribute) == lengths &&
                !lower_attribute(state, info, attribute, node)) {
                return false;
            }
        }
    }
    if (!check_media_attributes(state, element, info)) {
        return false;
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
