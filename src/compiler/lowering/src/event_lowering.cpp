// SPDX-License-Identifier: MIT

// Event attributes of slice 7 (docs/specs/jsx-subset-v1.md section 9). The value is a declared
// handler (`bind::` or `handler::` id), an inline setter arrow (a `handler::N` record) or a state
// setter reference (a `handler::N` record with one `set` action); the payload type of the event
// comes from the shared schema table or, for a manifest custom event (issue #1432 slice 6), from
// the generated payload record named by the manifest.

#include "node_lowering_internal.hpp"
#include "record_internal.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

// A setter reference (subset 9.1) receives the primary member of the payload record when it has
// one, and the whole payload otherwise.
void setter_action_value(std::string_view primary, ir::Action& action) {
    if (!primary.empty()) {
        action.value = ir::make_ref("e." + std::string(primary));
    } else {
        action.value = ir::make_ref("e");
    }
}

bool lower_event_arrow(NodeState& state, std::string_view jsx_name, std::string_view payload,
                       const jsx::Expr& arrow, jsx::Span span, ir::Node& node) {
    if (arrow.params.size() > 1) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "an event handler takes at most one parameter (subset 9.4)", span);
        return false;
    }
    std::vector<ir::Param> params;
    if (!arrow.params.empty()) {
        if (payload.empty()) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "the payload of `" + std::string(jsx_name) +
                          "` is defined by the manifest, not by the schema",
                      span);
            return false;
        }
        bool destructured = false;
        for (const jsx::ParamPatternBinding& binding : arrow.param_bindings) {
            if (binding.param == 0 && !binding.path.empty()) {
                destructured = true;
                break;
            }
        }
        params.push_back(
            ir::Param{destructured ? std::string("@p0") : arrow.params[0], std::string(payload)});
    }
    std::vector<std::string> captures;
    HandlerActionsResult actions =
        lower_handler_actions(arrow, state.context, state.names.locals(), &captures, params);
    if (!actions) {
        if (!state.error && !actions.error().empty()) {
            state.error = actions.error().front();
        }
        return false;
    }
    if (const std::optional<jsx::Diagnostic> violation =
            check_callback_calls(state.context, params, *actions, arrow.span)) {
        state.error = violation;
        return false;
    }
    const std::string id = state.hooks.add_handler(
        std::move(params), std::move(*actions),
        to_source_span(state.context.source_map, arrow.span, state.context.file),
        std::move(captures));
    node.events[std::string(jsx_name)] = id;
    return true;
}

bool lower_setter_reference(NodeState& state, std::string_view jsx_name, std::string_view payload,
                            std::string_view primary, const NamedSetter& setter, jsx::Span span,
                            ir::Node& node) {
    if (payload.empty()) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + std::string(jsx_name) + "` has no payload record to pass to a setter",
                  span);
        return false;
    }
    ir::Action action;
    action.kind = ir::ActionKind::Set;
    action.target = setter.state_id;
    setter_action_value(primary, action);
    std::vector<ir::Action> actions;
    actions.push_back(std::move(action));
    std::vector<ir::Param> params;
    params.push_back(ir::Param{"e", std::string(payload)});
    const std::string id =
        state.hooks.add_handler(std::move(params), std::move(actions),
                                to_source_span(state.context.source_map, span, state.context.file));
    node.events[std::string(jsx_name)] = id;
    return true;
}

bool lower_event_impl(NodeState& state, std::string_view jsx_name, std::string_view payload,
                      std::string_view primary, const jsx::Expr& value, jsx::Span span,
                      ir::Node& node) {
    if (value.kind == jsx::ExprKind::Arrow) {
        return lower_event_arrow(state, jsx_name, payload, value, span, node);
    }
    if (value.kind == jsx::ExprKind::Identifier) {
        if (const HandlerRef* handler = state.hooks.find_handler(value.text); handler != nullptr) {
            node.events[std::string(jsx_name)] = handler->id;
            return true;
        }
        if (const NamedSetter* setter = state.hooks.find_setter(value.text); setter != nullptr) {
            return lower_setter_reference(state, jsx_name, payload, primary, *setter, span, node);
        }
        const ForwardedCallback forwarded =
            forward_callback_prop(state, value.text, jsx_name, payload, span);
        if (forwarded.matched) {
            if (forwarded.handler_id.empty()) {
                return false;
            }
            node.events[std::string(jsx_name)] = forwarded.handler_id;
            return true;
        }
        fail_node(state, "TESSERA_IR_UNRESOLVED",
                  "`" + value.text +
                      "` is not a handler, a state setter or a callback prop of "
                      "this component",
                  span);
        return false;
    }
    fail_node(state, "TESSERA_IR_UNSUPPORTED", "an event value must be a handler (subset 9)", span);
    return false;
}

} // namespace

bool lower_event_value(NodeState& state, const ElementInfo& info, const schema::EventRow& event,
                       const jsx::Expr& value, jsx::Span span, ir::Node& node) {
    (void)info;
    std::string_view primary;
    if (const schema::TypeRecord* record = schema::find_type_record(event.payload);
        record != nullptr) {
        primary = record->primary;
    }
    return lower_event_impl(state, event.name, event.payload, primary, value, span, node);
}

bool lower_custom_event_value(NodeState& state, std::string_view jsx_name,
                              std::string_view payload_record, const jsx::Expr& value,
                              jsx::Span span, ir::Node& node) {
    // A generated custom-event payload record has no schema "primary" designation; a single-field
    // payload is passed as the setter value (the common `select` -> `setSelected` shape), a
    // multi-field payload as the whole record.
    std::string_view primary;
    if (!payload_record.empty() && state.context.records != nullptr) {
        if (const ir::RecordType* record = find_record(*state.context.records, payload_record);
            record != nullptr && record->members.size() == 1) {
            primary = record->members.front().name;
        }
    }
    return lower_event_impl(state, jsx_name, payload_record, primary, value, span, node);
}

} // namespace tessera::compiler::lowering::internal
