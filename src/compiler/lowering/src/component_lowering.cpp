// SPDX-License-Identifier: MIT

// Slice 9: attributes, callback props and children forwarding of a `Component` node
// (docs/specs/ir-v1.md section 3.4, docs/design/jsx-ir-lowering.md section 2, decision 7).
//
// A component reference is never inlined: its props keep their source attribute names with lowered
// value expressions, its callback props (`onX`) are events holding handler ids, and its children
// are the caller's static slot content (lowered in the caller's pre-order). Prop *types*, whether
// the target declares `children`, and the payload record of a callback prop belong to the type
// table (slice 4); until then the forms that would need them are rejected.

#include "callback_params_internal.hpp"
#include "form_prevent_default_internal.hpp"
#include "hook_lowering_internal.hpp"
#include "library_attribute_lowering.hpp"
#include "node_lowering_internal.hpp"
#include "spread_lowering.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

// `implied_param` is the scalar type of an unannotated arrow parameter, known only for a callback
// attribute of a library-lowered tag (`input type="range"` `onChange`, #1072).
bool is_callback_param_type(std::string_view type) {
    // A scalar (#1069; a string, #1091) or an event payload record (#1728), the parameter shapes an
    // intrinsic element handler takes. The generated binding checks it against the callee's prop.
    return type == "int" || ir::is_floating_type(type) || type == "bool" || type == "string" ||
           schema::find_type_record(type) != nullptr;
}

// Two to four annotated scalar parameters (ADR-162); nullopt for any other shape.
std::optional<std::vector<ir::Param>> lower_scalar_params(const jsx::Expr& arrow) {
    if (arrow.params.size() > ir::kMaxCallbackParams ||
        arrow.param_types.size() != arrow.params.size()) {
        return std::nullopt;
    }
    std::vector<ir::Param> params;
    for (std::size_t i = 0; i < arrow.params.size(); ++i) {
        if (arrow.params[i].empty() || !arrow.param_types[i]) {
            return std::nullopt;
        }
        const std::optional<std::string> type = lower_written_type(*arrow.param_types[i]);
        if (!type || !ir::is_callback_scalar(*type)) {
            return std::nullopt;
        }
        params.push_back(ir::Param{arrow.params[i], *type});
    }
    return params;
}

// ADR-162 item 4: a callback of several values is handed on only to a prop of the same type.
bool check_forwarded_values(NodeState& state, const ir::Node& node, std::string_view target,
                            std::string_view source, jsx::Span span) {
    if (state.context.declared_props == nullptr) {
        return true;
    }
    for (const ir::Prop& prop : *state.context.declared_props) {
        if (prop.name != source || ir::callback_param_types(prop.type).size() < 2) {
            continue;
        }
        const std::string_view wanted = callee_prop_type(state, node, target);
        if (!wanted.empty() && wanted != prop.type) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "callback prop `" + prop.name + "` has type `" + prop.type + "` but `" +
                          std::string(target) + "` takes `" + std::string(wanted) +
                          "`; forwarding needs the same type",
                      span);
            return false;
        }
    }
    return true;
}

bool lower_component_event(NodeState& state, std::string_view name, const jsx::Expr& value,
                           jsx::Span span, ir::Node& node, std::string_view implied_param = {},
                           bool form_submit = false) {
    if (value.kind == jsx::ExprKind::Arrow) {
        // The callee's prop types are not known here, so the one payload an arrow may take is a
        // scalar or an event payload record the caller annotates (`(v: int) => ...`, #1069;
        // `(e: PointerEvent) => ...`, #1728); it must match the prop, which the generated binding
        // checks.
        std::vector<ir::Param> params;
        const bool implied = !implied_param.empty() && value.params.size() == 1 &&
                             (value.param_types.empty() || !value.param_types[0]);
        const bool unannotated =
            value.params.size() == 1 &&
            (value.param_types.empty() || (value.param_types.size() == 1 && !value.param_types[0]));
        // #1140 item 3: a `<form onSubmit>` arrow that takes one unannotated parameter is
        // judged on its lowered actions below instead of the parameter shape alone.
        const bool judge_actions = form_submit && unannotated && !implied;
        const std::optional<std::vector<ir::Param>> inferred =
            implied ? std::nullopt : infer_callback_params(state, node, name, value);
        if (inferred) {
            params = *inferred;
        } else if (value.params.size() > 1) {
            // ADR-162: a prefix of several scalar parameters, each annotated; the generated binding
            // checks them against the prop.
            const std::optional<std::vector<ir::Param>> several = lower_scalar_params(value);
            if (!several) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "a callback prop of a component reference takes at most four parameters, "
                          "and with two or more each is annotated `int`, `float`, `double`, "
                          "`bool` or `string` (component-model-v1 section 3)",
                          span, "write `(id: string, index: int) => ...`");
                return false;
            }
            params = *several;
        } else if (value.params.size() == 1 && !implied && !judge_actions &&
                   (form_submit || value.param_types.size() != 1 || !value.param_types[0])) {
            fail_node(
                state, "TESSERA_IR_UNSUPPORTED",
                "a callback prop of a component reference takes no parameter, or one "
                "parameter annotated `int`, `float`, `bool`, `string` or an event payload record "
                "(component-model-v1 section 3)",
                span, "write `(v: int) => ...` or `(e: PointerEvent) => ...`");
            return false;
        }
        if (implied && value.params.size() == 1) {
            params.push_back(ir::Param{value.params[0], std::string(implied_param)});
        } else if (!inferred && value.params.size() == 1 && !judge_actions) {
            const std::optional<std::string> type = lower_written_type(*value.param_types[0]);
            if (!type || !is_callback_param_type(*type)) {
                fail_node(
                    state, "TESSERA_IR_UNSUPPORTED",
                    "parameter `" + value.params[0] +
                        "` of a callback prop must be `int`, `float`, `bool`, `string` or an event "
                        "payload record (for example `PointerEvent`)",
                    value.param_types[0]->span);
                return false;
            }
            params.push_back(ir::Param{value.params[0], *type});
        }
        std::vector<std::string> captures;
        HandlerActionsResult actions =
            lower_handler_actions(value, state.context, state.names.locals(), &captures);
        if (!actions) {
            if (!state.error && !actions.error().empty()) {
                state.error = actions.error().front();
            }
            return false;
        }
        if (judge_actions) {
            // #1140 item 3: read the parameter only through `e.preventDefault()` and the arrow
            // is the payload-free `Form` `onSubmit` handler; the no-op requests are dropped.
            // Any other read keeps the callback-parameter rejection.
            const std::string& param = value.params[0];
            if (!has_form_prevent_default_action(*actions) || actions_read_param(*actions, param)) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "a callback prop of a component reference takes no parameter, or one "
                          "parameter annotated `int`, `float`, `bool`, `string` or an event "
                          "payload record "
                          "(component-model-v1 section 3)",
                          span, "write `(v: int) => ...` or `(e: PointerEvent) => ...`");
                return false;
            }
            drop_form_prevent_default_actions(*actions);
        }
        if (const std::optional<jsx::Diagnostic> violation =
                check_callback_calls(state.context, params, *actions, value.span)) {
            state.error = violation;
            return false;
        }
        const std::string id = state.hooks.add_handler(
            std::move(params), std::move(*actions),
            to_source_span(state.context.source_map, value.span, state.context.file),
            std::move(captures));
        node.events[std::string(name)] = id;
        return true;
    }
    if (value.kind == jsx::ExprKind::Identifier) {
        if (const HandlerRef* handler = state.hooks.find_handler(value.text); handler != nullptr) {
            node.events[std::string(name)] = handler->id;
            return true;
        }
        // A payload-free callback prop of this component handed on to the child's callback prop.
        // The child's payload record is not known here (slice 4), so only `() => void` forwards.
        const ForwardedCallback forwarded =
            forward_callback_prop(state, value.text, name, {}, span, true);
        if (forwarded.matched) {
            if (forwarded.handler_id.empty() ||
                !check_forwarded_values(state, node, name, value.text, span)) {
                return false;
            }
            node.events[std::string(name)] = forwarded.handler_id;
            return true;
        }
        if (state.hooks.find_setter(value.text) != nullptr) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "a setter reference needs the callback payload type (slice 4)", span);
            return false;
        }
        fail_node(state, "TESSERA_IR_UNRESOLVED",
                  "`" + value.text + "` is not a handler of this component", span);
        return false;
    }
    fail_node(state, "TESSERA_IR_UNSUPPORTED",
              "a callback prop of a component reference must be a handler (subset 9)", span);
    return false;
}

bool lower_ref(NodeState& state, const jsx::Expr& value, jsx::Span span, ir::Node& node) {
    if (value.kind != jsx::ExprKind::Identifier) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`ref` must name a `useRef`", span);
        return false;
    }
    if (state.hooks.find_ref(value.text) == nullptr) {
        fail_node(state, "TESSERA_IR_UNRESOLVED",
                  "`" + value.text + "` is not a `useRef` of this component", span);
        return false;
    }
    return state.hooks.set_ref_target(value.text, node.id);
}

bool check_prop_value(NodeState& state, const jsx::Expr& value, jsx::Span span) {
    if (value.kind == jsx::ExprKind::Jsx) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a JSX element is not a prop value; component references are nodes (slice 9)",
                  span);
        return false;
    }
    if (classify_control(value) != ControlKind::None) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a conditional or list loop cannot be an attribute value (slice 8)", span);
        return false;
    }
    return true;
}

// `mount` on a component reference (ADR-087 slice 6): `lazy` is the default and is stored as empty.
bool set_mount(NodeState& state, const std::string& text, jsx::Span span, ir::Node& node) {
    if (text != "lazy" && text != "eager" && text != "idle") {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`mount` is `lazy`, `eager` or `idle`, not `" + text + "`", span);
        return false;
    }
    node.mount = text == "lazy" ? std::string() : text;
    return true;
}

bool apply_expression(NodeState& state, std::string_view name, const jsx::Expr& value,
                      jsx::Span span, ir::Node& node, std::string_view implied_param = {},
                      bool form_submit = false) {
    if (name == "children") {
        // Section 3.4: the slot is not an attribute; the caller writes it between the tags.
        fail_node(state, "TESSERA_IR_SLOT",
                  "`children` is a slot attribute on a component reference", span,
                  "write the nodes between `<Card>` and `</Card>`");
        return false;
    }
    if (is_event_name(name)) {
        return lower_component_event(state, name, value, span, node, implied_param, form_submit);
    }
    if (name == "key") {
        ir::ExprPtr key = lower_node_expression(state, value);
        if (!key) {
            return false;
        }
        node.key = std::move(key);
        return true;
    }
    if (name == "ref") {
        return lower_ref(state, value, span, node);
    }
    if (name == "mount") {
        if (value.kind != jsx::ExprKind::String) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "`mount` must be a string literal", span);
            return false;
        }
        return set_mount(state, value.text, span, node);
    }
    if (name == "automationId") {
        if (value.kind != jsx::ExprKind::String) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "`automationId` must be a string literal",
                      span);
            return false;
        }
        node.automation_id = value.text;
        return true;
    }
    if (name == "style") {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`style` on a component reference needs the component's prop type (slice 4)",
                  span);
        return false;
    }
    // Issue #463: a `className` that reads a CSS module folds to its scoped class here too, so a
    // component reference accepts the same `styles.<class>` form as an intrinsic element.
    if (name == "className") {
        CssModuleClass css = resolve_css_module_class(state, value);
        if (css.kind == CssModuleClass::Kind::Error) {
            return false;
        }
        if (css.kind == CssModuleClass::Kind::Resolved) {
            node.props["className"] = ir::make_literal(std::move(css.text));
            return true;
        }
        if (css.kind == CssModuleClass::Kind::Expression) {
            node.props["className"] = std::move(css.expression);
            return true;
        }
    }
    // A component reference has no intrinsic schema: `onX` names are events by convention, and any
    // other attribute whose value names a declared handler (or is a payload-free inline arrow) is a
    // callback prop too (docs/specs/component-model-v1.md section 3, `Form`'s `validate`). The
    // target's declared prop record decides whether it is a callback; codegen rejects a value prop
    // bound as an event and vice versa.
    if (!is_interpreted_function_prop(state, name, value) &&
        (value.kind == jsx::ExprKind::Arrow || (value.kind == jsx::ExprKind::Identifier &&
                                                state.hooks.find_handler(value.text) != nullptr))) {
        return lower_component_event(state, name, value, span, node);
    }
    // ADR-131: JSX, a conditional of JSX or an element array fills a named or indexed slot.
    if (const std::optional<bool> slot = lower_slot_attribute(state, name, value, span, node)) {
        return *slot;
    }
    if (!check_prop_value(state, value, span)) {
        return false;
    }
    if (value.kind == jsx::ExprKind::Object || is_object_array_value(value)) {
        return lower_record_prop(state, name, value, span, node);
    }
    ir::ExprPtr lowered = lower_node_expression(state, value);
    if (!lowered) {
        return false;
    }
    node.props[std::string(name)] = std::move(lowered);
    return true;
}

bool apply_literal(NodeState& state, std::string_view name, ir::ExprPtr value, jsx::Span span,
                   ir::Node& node) {
    if (name == "children") {
        fail_node(state, "TESSERA_IR_SLOT",
                  "`children` is a slot attribute on a component reference", span,
                  "write the nodes between `<Card>` and `</Card>`");
        return false;
    }
    if (is_event_name(name)) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a callback prop of a component reference must be a handler (subset 9)", span);
        return false;
    }
    if (name == "key") {
        node.key = std::move(value);
        return true;
    }
    if (name == "ref") {
        fail_node(state, "TESSERA_IR_UNSUPPORTED", "`ref` needs a `useRef` name", span);
        return false;
    }
    if (name == "mount") {
        if (value->kind != ir::ExprKind::Literal ||
            !std::holds_alternative<std::string>(value->literal)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "`mount` must be a string literal", span);
            return false;
        }
        return set_mount(state, std::get<std::string>(value->literal), span, node);
    }
    if (name == "automationId") {
        if (value->kind != ir::ExprKind::Literal ||
            !std::holds_alternative<std::string>(value->literal)) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED", "`automationId` must be a string literal",
                      span);
            return false;
        }
        node.automation_id = std::get<std::string>(value->literal);
        return true;
    }
    if (name == "style") {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`style` on a component reference needs the component's prop type (slice 4)",
                  span);
        return false;
    }
    if (!reject_slot_literal(state, name, span, node)) {
        return false;
    }
    node.props[std::string(name)] = std::move(value);
    return true;
}

bool lower_spread(NodeState& state, const jsx::JsxAttribute& attribute, ir::Node& node) {
    return expand_spread_fields(
        state, attribute, [&](std::string_view field, const jsx::Expr& value, jsx::Span span) {
            return apply_expression(state, field, value, span, node);
        });
}

} // namespace

bool lower_component_attributes(NodeState& state, const jsx::JsxNode& element,
                                const ElementInfo& info, ir::Node& node) {
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        std::string_view name = attribute.name;
        std::string_view implied_param;
        if (info.library != nullptr && attribute.kind != jsx::JsxAttrKind::Spread) {
            const std::optional<std::string_view> renamed =
                library_attribute_name(state, info, attribute);
            if (!renamed) {
                return false;
            }
            if (renamed->empty()) {
                continue;
            }
            name = *renamed;
            for (const schema::LibraryAttr& row : info.library->attrs) {
                if (row.name == attribute.name) {
                    implied_param = row.callback_param;
                }
            }
        }
        switch (attribute.kind) {
        case jsx::JsxAttrKind::Spread:
            if (const std::optional<bool> spread =
                    lower_dynamic_component_spread(state, info, attribute, node)) {
                if (!*spread) {
                    return false;
                }
                continue;
            }
            if (!lower_spread(state, attribute, node)) {
                return false;
            }
            break;
        case jsx::JsxAttrKind::Flag:
            if (!apply_literal(state, name, ir::make_literal(true), attribute.span, node)) {
                return false;
            }
            break;
        case jsx::JsxAttrKind::String:
            if (!apply_literal(state, name, ir::make_literal(attribute.string_value),
                               attribute.span, node)) {
                return false;
            }
            break;
        case jsx::JsxAttrKind::Expression: {
            if (!attribute.expr) {
                fail_node(state, "TESSERA_IR_MALFORMED", "an attribute has no expression",
                          attribute.span);
                return false;
            }
            // #1140 item 3: only the lowercase `<form>` tag's `onSubmit` accepts the
            // `e.preventDefault()` idiom; a component reference written `Form` keeps the strict
            // payload-free shape.
            const bool form_submit =
                info.library != nullptr && info.library->tag == "form" && name == "onSubmit";
            if (!apply_expression(state, name, *attribute.expr, attribute.span, node, implied_param,
                                  form_submit)) {
                return false;
            }
            break;
        } break;
        }
    }
    return info.library == nullptr || finish_library_attributes(state, element, info, node);
}

} // namespace tessera::compiler::lowering::internal
