// SPDX-License-Identifier: MIT

// Event payload/event-name tables, generated dispatch-adapters and their emission.

#include "emit_dynamic.hpp"
#include "emit_events.hpp"
#include "emit_handler_captures.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

constexpr PayloadRecord kPayloads[] = {
    {"PointerEvent", "PointerEventInfo", "pointer_event_info"},
    {"ClickEvent", "ClickEvent", "click_event"},
    {"KeyEvent", "KeyEventInfo", "key_event_info"},
    {"FocusEvent", "FocusEventInfo", "focus_event_info"},
    {"TextChangeEvent", "TextChangeEvent", "text_change_event"},
    {"TextSubmitEvent", "TextSubmitEvent", "text_submit_event"},
    {"TextSelection", "TextSelection", "text_selection_event"},
    {"CompositionEvent", "CompositionEvent", "composition_event"},
    {"ScrollEvent", "ScrollEventInfo", "scroll_event_info"},
    {"WheelEvent", "WheelEventInfo", "wheel_event_info"},
    {"ContextMenuEvent", "ContextMenuEventInfo", "context_menu_event_info"},
    {"LongPressEvent", "LongPressEventInfo",
     "long_press_event_info"}, // Delivered by layout observation, not a scene Event: the converter
                               // is never applied.
    {"SizeChangeEvent", "SizeChangeEvent", ""},
    // Delivered by the paint sink through ImageLoadTracker, not a scene Event (#1358).
    {"ImageLoadEvent", "ImageLoadEvent", ""},
    {"AnimationEvent", "AnimationEventInfo", "animation_event_info"},
    {"TransitionEvent", "TransitionEventInfo", "transition_event_info"},
    {"ErrorInfo", "ErrorInfo", "error_info"},
};

struct EventTypeMapping {
    std::string_view jsx_name;
    std::string_view enum_name;
};

// The JSX event names the scene can dispatch today. onClick maps to the synthesized Click event
// (same-target pointer press/release, Enter/Space on a focused button, accessibility invoke);
// onPointerUp stays the raw release. onKeyDown is the tracking event (a controlled field's editor
// consumes Enter, so its `onKeyDown` runs first and the submit follows from the runtime, see
// below); `onSubmit` maps to the scene's `TextSubmit`, which the field's runtime dispatches on
// Enter.
constexpr EventTypeMapping kEventTypes[] = {
    {"onClick", "Click"},
    {"onDoubleClick", "DoubleClick"},
    {"onPointerDown", "PointerDown"},
    {"onPointerUp", "PointerUp"},
    {"onPointerMove", "PointerMove"},
    {"onPointerCancel", "PointerCancel"},
    {"onPointerOver", "PointerOver"},
    {"onPointerOut", "PointerOut"},
    {"onPointerEnter", "PointerEnter"},
    {"onPointerLeave", "PointerLeave"},
    {"onKeyDown", "KeyDown"},
    {"onKeyUp", "KeyUp"},
    {"onWheel", "Wheel"},
    // The container's own Scroll event (emit_scroll_event): a Scroll intrinsic's `onScroll`
    // binds like any other scene event. VirtualList/VirtualGrid keep their collection-level
    // path below and never reach this table (#1617: Carousel reads the live offset/metrics).
    {"onScroll", "Scroll"},
    {"onContextMenu", "ContextMenu"},
    {"onLongPress", "LongPress"},
    {"onFocus", "Focus"},
    {"onBlur", "Blur"},
    {"onChange", "EditText"},
    {"onSubmit", "TextSubmit"},
    // The animation runtime's life-cycle events, delivered bubbling by the frame pipeline.
    {"onAnimationStart", "AnimationStart"},
    {"onAnimationIteration", "AnimationIteration"},
    {"onAnimationEnd", "AnimationEnd"},
    {"onAnimationCancel", "AnimationCancel"},
    {"onTransitionRun", "TransitionRun"},
    {"onTransitionStart", "TransitionStart"},
    {"onTransitionEnd", "TransitionEnd"},
    {"onTransitionCancel", "TransitionCancel"},
};

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

const EventTypeMapping* find_event_type(std::string_view jsx_name) {
    for (const EventTypeMapping& mapping : kEventTypes) {
        if (mapping.jsx_name == jsx_name) {
            return &mapping;
        }
    }
    return nullptr;
}

std::string adapter_function_name(unsigned ordinal, std::string_view jsx_name) {
    std::string name = "event_adapter_" + std::to_string(ordinal) + "_";
    for (const char c : jsx_name) {
        name += (std::isalnum(static_cast<unsigned char>(c)) != 0) ? c : '_';
    }
    return name;
}

const ir::Handler* find_handler(const ir::Component& component, std::string_view id) {
    for (const ir::Handler& handler : component.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

const ir::Binding* find_binding(const std::vector<const ir::Binding*>& bindings,
                                std::string_view id) {
    for (const ir::Binding* binding : bindings) {
        if (binding->id == id) {
            return binding;
        }
    }
    return nullptr;
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.rfind(prefix, 0) == 0;
}

} // namespace

const PayloadRecord* find_payload(std::string_view record) {
    for (const PayloadRecord& payload : kPayloads) {
        if (payload.record == record) {
            return &payload;
        }
    }
    return nullptr;
}

std::string handler_type(std::string_view ir_type) {
    if (const PayloadRecord* payload = find_payload(ir_type)) {
        return "tessera::ui::" + std::string(payload->cpp_type);
    }
    const std::optional<std::string> mapped = cpp_type(ir_type);
    return mapped ? *mapped : std::string();
}

std::string stop_clear(std::string_view owner) {
    return std::string(owner) + "->stop_propagation_requested_ = false;";
}

std::string stop_readback(std::string_view owner) {
    const std::string flag = std::string(owner) + "->stop_propagation_requested_";
    return "if (" + flag + ") { " + flag + " = false; event.stop_propagation(); }";
}

std::string prevent_clear(std::string_view owner) {
    return std::string(owner) + "->prevent_default_requested_ = false;";
}

std::string prevent_readback(std::string_view owner) {
    const std::string flag = std::string(owner) + "->prevent_default_requested_";
    return "if (" + flag + ") { " + flag + " = false; event.prevent_default = true; }";
}

std::string method_name(std::string_view id) {
    std::string out;
    for (const char c : id) {
        if (c == ':') {
            if (out.empty() || out.back() != '_') {
                out += '_';
            }
            continue;
        }
        out += c;
    }
    return out;
}

std::optional<PayloadParams> payload_params(const std::vector<ir::Param>& params) {
    PayloadParams out;
    if (params.empty()) {
        out.decl = "const tessera::ui::Event& event";
        out.types = "const tessera::ui::Event&";
        out.args = "event";
        out.names = {"event"};
        return out;
    }
    const auto scalar_type = [](const std::string& ir_type) -> std::string {
        if (ir_type == "int" || ir::is_floating_type(ir_type) || ir_type == "bool") {
            // A scalar callback handler (#1069): the caller's lambda passes the value itself.
            return ir_type;
        }
        if (ir_type == "string") {
            // A behavior callback payload (#1169): the generated base converts the engine's text
            // view.
            return "const std::string&";
        }
        return {};
    };
    if (params.size() == 1) {
        const ir::Param& only = params.front();
        const std::string name = only.name.empty() ? "event" : only.name;
        std::string type = scalar_type(only.type);
        if (type.empty()) {
            const PayloadRecord* payload = find_payload(only.type);
            if (payload == nullptr) {
                return std::nullopt;
            }
            out.typed = true;
            type = "const tessera::ui::" + std::string(payload->cpp_type) + "&";
        }
        out.decl = type + " " + name;
        out.types = type;
        out.args = name;
        out.names = {name};
        return out;
    }
    // Several parameters (#1178): a behavior callback with a multi-value payload. Each is a
    // scalar, a string, or (#1188) a `KeyEvent`/`PointerEvent` record the behavior carries by
    // value.
    for (std::size_t i = 0; i < params.size(); ++i) {
        std::string type = scalar_type(params[i].type);
        if (type.empty()) {
            if (params[i].type != "KeyEvent" && params[i].type != "PointerEvent") {
                return std::nullopt;
            }
            type =
                "const tessera::ui::" + std::string(find_payload(params[i].type)->cpp_type) + "&";
        }
        const std::string name =
            params[i].name.empty() ? "arg" + std::to_string(i) : params[i].name;
        const char* separator = i == 0 ? "" : ", ";
        out.decl += separator + type + " " + name;
        out.types += separator + type;
        out.args += separator + name;
        out.names.push_back(name);
    }
    return out;
}

std::optional<std::string> payload_signature(const std::vector<ir::Param>& params, bool& typed,
                                             std::string& param_name) {
    const std::optional<PayloadParams> parsed = payload_params(params);
    typed = false;
    param_name = "event";
    if (!parsed) {
        return std::nullopt;
    }
    typed = parsed->typed;
    param_name = parsed->args;
    return parsed->decl;
}

bool collect_event_adapters(const ir::Node& node, const ir::Component& component,
                            const std::vector<const ir::Binding*>& bindings,
                            const std::vector<ControlledInput>& controlled_inputs,
                            unsigned& ordinal, std::vector<EventAdapter>& adapters,
                            std::string& error, const DynamicPlan* plan, bool in_item_template,
                            std::span<const ir::RecordType> records) {
    ++ordinal;
    // Issue #1199: the list template this node sits in, when the walk is inside a template. A
    // handler that reads the loop names then binds per item: its adapter's context is the item
    // record's adapter object, not the owner component (emit_item_captures.cpp).
    const ListTemplate* template_owner = nullptr;
    if (plan != nullptr) {
        for (const ListTemplate& list : plan->lists) {
            if (ordinal >= list.ordinal && ordinal < list.subtree_end) {
                template_owner = &list;
                break;
            }
        }
    }
    const auto controlled =
        std::any_of(controlled_inputs.begin(), controlled_inputs.end(),
                    [&](const ControlledInput& input) { return input.ordinal == ordinal; });
    // A Component node's `events` are callback props (docs/specs/component-model-v1.md section 3):
    // apply_props() binds them into the instance's generated callable, so they are not scene
    // events.
    // An Overlay's `onDismiss` (ADR-081) is the OverlayBinding callback, wired by emit_overlay.cpp.
    const bool callback_props =
        node.kind == ir::NodeKind::Component || node.kind == ir::NodeKind::Overlay;
    const bool virtual_collection =
        node.kind == ir::NodeKind::VirtualList || node.kind == ir::NodeKind::VirtualGrid;
    for (const auto& [jsx_name, target] : node.events) {
        if (callback_props) {
            continue;
        }
        if (virtual_collection && (jsx_name == "onScroll" || jsx_name == "onEndReached")) {
            // The collection-level events are driven by the generated scroll entry point
            // (emit_virtual_scroll.cpp), not through a scene EventType adapter.
            continue;
        }
        if (starts_with(target, "form::")) {
            // The click action of a `<button type="submit"|"reset">`: append_form_button_adapters
            // binds it to the enclosing Form's controller.
            continue;
        }
        if (controlled && jsx_name == "onChange") {
            // Bound through TextChangeBinding by emit_controlled_wiring, not the generic adapter.
            continue;
        }
        const bool size_change = jsx_name == "onSizeChange";
        // `onLoad`/`onError` are the image load outcome only on an `Image` node (#1358, ADR-098).
        // ErrorBoundary also declares `onError` (with an ErrorInfo payload), which keeps its own
        // path; another element naming `onLoad` has no scene EventType and is rejected below.
        const bool image_node = node.kind == ir::NodeKind::Image;
        const bool image_load = image_node && jsx_name == "onLoad";
        const bool image_load_error = image_node && jsx_name == "onError";
        if ((size_change || image_load || image_load_error) && in_item_template) {
            return fail(error, "`" + jsx_name +
                                   "` inside a virtual item template is not "
                                   "supported yet (a realized row would need its own observation)");
        }
        const EventTypeMapping* mapping =
            (size_change || image_load || image_load_error) ? nullptr : find_event_type(jsx_name);
        if (mapping == nullptr && !size_change && !image_load && !image_load_error) {
            return fail(error, "event `" + jsx_name + "` has no scene EventType in this slice");
        }
        const std::vector<ir::Param>* params = nullptr;
        std::string method;
        bool stops = false;
        bool prevents = false;
        const ir::Handler* capturing_handler = nullptr;
        if (starts_with(target, "handler::")) {
            const ir::Handler* handler = find_handler(component, target);
            if (handler == nullptr) {
                return fail(error,
                            "event `" + jsx_name + "` names unknown handler `" + target + "`");
            }
            if (!handler->captures.empty() && template_owner == nullptr) {
                // Outside a list template there is no loop to supply the names (the validator
                // reports the unresolved capture first); inside one, the item record's adapter
                // object carries them (#1199).
                return fail(error, "event `" + jsx_name + "` handler `" + handler->id +
                                       "` reads loop names, but no enclosing list template "
                                       "declares them");
            }
            if (!handler->captures.empty() && size_change) {
                return fail(error, "`onSizeChange` inside a virtual item template is not supported "
                                   "yet (a realized row would need its own observation)");
            }
            if (!handler->captures.empty() && (image_load || image_load_error)) {
                return fail(error, "`" + jsx_name +
                                       "` inside a virtual item template is not supported yet");
            }
            capturing_handler = handler->captures.empty() ? nullptr : handler;
            stops = handler_stops_propagation(*handler);
            prevents = handler_prevents_default(*handler);
            params = &handler->params;
            method = method_name(handler->id);
        } else if (starts_with(target, "bind::")) {
            const ir::Binding* binding = find_binding(bindings, target);
            if (binding == nullptr) {
                return fail(error,
                            "event `" + jsx_name + "` names unknown binding `" + target + "`");
            }
            params = &binding->params;
            method = binding->region;
        } else {
            return fail(error, "event `" + jsx_name + "` names neither a handler nor a binding");
        }
        bool typed = false;
        std::string param_name;
        const std::optional<std::string> signature = payload_signature(*params, typed, param_name);
        if (!signature) {
            return fail(error, "event `" + jsx_name + "` payload record `" + params->front().type +
                                   "` has no C++ record");
        }
        if (!params->empty() && params->front().type == "string") {
            return fail(error,
                        "event `" + jsx_name +
                            "` handler takes a string, which only a behavior callback passes");
        }
        EventAdapter adapter;
        adapter.ordinal = ordinal;
        adapter.jsx_name = jsx_name;
        if (size_change) {
            if (typed && params->front().type != "SizeChangeEvent") {
                return fail(error, "`onSizeChange` handler parameter must be a SizeChangeEvent");
            }
            adapter.size_change = true;
            adapter.reads_size = typed;
            adapter.function = "on_size_change_" + std::to_string(ordinal);
            adapter.call = "component->" + method + "(" +
                           (typed ? "tessera::ui::SizeChangeEvent{size.width, size.height, "
                                    "size.content_width, size.content_height}"
                                  : "tessera::ui::Event{}") +
                           ");";
            adapters.push_back(std::move(adapter));
            continue;
        }
        if (image_load || image_load_error) {
            // The load outcome (#1358, ADR-098): the tracker's thunk records the report and the
            // generated dispatch_image_loads() calls the handler after paint. Neither is a scene
            // Event, so `event_type` stays empty and emit_event_adapters writes the tracker form.
            if (image_load_error) {
                if (typed) {
                    return fail(error, "`onError` takes no payload; only `onLoad` passes an index");
                }
                adapter.image_load_error = true;
                adapter.method = method;
                adapter.function = "image_error_" + std::to_string(ordinal);
                // The declared handler method takes the generated `(const Event&)` form (no
                // payload); the thunk and dispatch pass an empty Event, matching a scene event
                // with no payload.
                adapter.call = "component->" + method + "(tessera::ui::Event{});";
            } else {
                if (typed && params->front().type != "ImageLoadEvent") {
                    return fail(error, "`onLoad` handler parameter must be an ImageLoadEvent");
                }
                adapter.image_load = true;
                adapter.function = "image_load_" + std::to_string(ordinal);
                adapter.image_load_typed = typed;
                adapter.method = method;
                adapter.call = "component->" + method + "(" +
                               (typed ? "tessera::ui::ImageLoadEvent{static_cast<int>(index)}"
                                      : "tessera::ui::Event{}") +
                               ");";
            }
            adapters.push_back(std::move(adapter));
            continue;
        }
        const std::string conversion =
            typed ? "tessera::ui::" + std::string(find_payload(params->front().type)->converter) +
                        "(event)"
                  : "event";
        adapter.event_type = "tessera::ui::EventType::" + std::string(mapping->enum_name);
        adapter.function = adapter_function_name(ordinal, jsx_name);
        adapter.call = "component->" + method + "(" + conversion + ");";
        adapter.stops = stops;
        adapter.prevents = prevents;
        if (stops || prevents) {
            // Cleared first: another path (a reducer dispatch) may have run the same handler.
            if (stops) {
                adapter.call = stop_clear("component") + " " + adapter.call;
            }
            if (prevents) {
                adapter.call = prevent_clear("component") + " " + adapter.call;
            }
            if (stops) {
                adapter.call += " " + stop_readback("component");
            }
            if (prevents) {
                adapter.call += " " + prevent_readback("component");
            }
        }
        if (capturing_handler != nullptr) {
            // The item-scoped adapter calls the handler with its captures first, so it is never
            // installed by `emit_event_adapters`; the free function is emitted beside them and the
            // item builder binds the node (emit_item_captures.cpp).
            adapter.item_capture = true;
            adapter.item_ordinal = template_owner->ordinal;
            adapter.handler_id = capturing_handler->id;
            adapter.method = method;
            adapter.event_argument = conversion;
            if (!resolve_handler_captures(*capturing_handler, *template_owner, adapter.captures,
                                          error, records)) {
                return false;
            }
            unsigned slot = 0;
            for (const EventAdapter& existing : adapters) {
                if (existing.item_capture && existing.item_ordinal == template_owner->ordinal) {
                    ++slot;
                }
            }
            adapter.capture_slot = slot;
        }
        adapters.push_back(std::move(adapter));
    }
    for (const ir::Node& child : node.children) {
        if (!collect_event_adapters(child, component, bindings, controlled_inputs, ordinal,
                                    adapters, error, plan, in_item_template, records)) {
            return false;
        }
    }
    // ir-v1 section 3.5: a virtual item template is not a child, but its nodes take the same
    // pre-order ordinal as the plan and may bind events (a row click handler).
    if (node.item_template &&
        !collect_event_adapters(*node.item_template, component, bindings, controlled_inputs,
                                ordinal, adapters, error, plan, true, records)) {
        return false;
    }
    // ADR-067 item 2: a boundary's fallback subtree is walked right after its content subtree, the
    // same order the plan and emit_node use, so every later ordinal stays aligned. A fallback may
    // bind events like any other subtree.
    if (node.fallback &&
        !collect_event_adapters(*node.fallback, component, bindings, controlled_inputs, ordinal,
                                adapters, error, plan, in_item_template, records)) {
        return false;
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
