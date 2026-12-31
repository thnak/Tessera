// SPDX-License-Identifier: MIT

// Event payload records, the JSX event-name table and the handler parameter lists derived from
// them; split from emit_events.cpp, which keeps the adapter collection and emission.

#include "emit_events.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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
    {"GestureEvent", "GestureEventInfo", "gesture_event_info"},
    {"SizeChangeEvent", "SizeChangeEvent", ""},
    // Delivered by the paint sink through ImageLoadTracker, not a scene Event (#1358).
    {"ImageLoadEvent", "ImageLoadEvent", ""},
    {"AnimationEvent", "AnimationEventInfo", "animation_event_info"},
    {"TransitionEvent", "TransitionEventInfo", "transition_event_info"},
    {"ErrorInfo", "ErrorInfo", "error_info"},
    // Delivered by MediaBinding, not a scene Event (#1301).
    {"MediaEvent", "media::MediaEventInfo", ""},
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
    {"onKeyDownCapture", "KeyDown", true},
    {"onKeyUpCapture", "KeyUp", true},
    {"onWheel", "Wheel"},
    // The container's own Scroll event (emit_scroll_event): a Scroll intrinsic's `onScroll`
    // binds like any other scene event. VirtualList/VirtualGrid keep their collection-level
    // path below and never reach this table (#1617: Carousel reads the live offset/metrics).
    {"onScroll", "Scroll"},
    {"onContextMenu", "ContextMenu"},
    {"onLongPress", "LongPress"},
    {"onTap", "Tap"},
    {"onDoubleTap", "DoubleTap"},
    {"onDrag", "Drag"},
    {"onSwipe", "Swipe"},
    {"onPinch", "Pinch"},
    {"onRotate", "Rotate"},
    {"onTapCapture", "Tap", true},
    {"onDoubleTapCapture", "DoubleTap", true},
    {"onDragCapture", "Drag", true},
    {"onSwipeCapture", "Swipe", true},
    {"onPinchCapture", "Pinch", true},
    {"onRotateCapture", "Rotate", true},
    {"onLongPressCapture", "LongPress", true},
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

} // namespace

const EventTypeMapping* find_event_type(std::string_view jsx_name) {
    for (const EventTypeMapping& mapping : kEventTypes) {
        if (mapping.jsx_name == jsx_name) {
            return &mapping;
        }
    }
    return nullptr;
}

const PayloadRecord* find_payload(std::string_view record) {
    for (const PayloadRecord& payload : kPayloads) {
        if (payload.record == record) {
            return &payload;
        }
    }
    return nullptr;
}

std::string handler_type(std::string_view ir_type, std::span<const ir::RecordType> records) {
    if (const PayloadRecord* payload = find_payload(ir_type)) {
        return "tessera::ui::" + std::string(payload->cpp_type);
    }
    for (const ir::RecordType& record : records) {
        if (record.name == ir_type) {
            return record.name;
        }
    }
    const std::optional<std::string> mapped = cpp_type(ir_type);
    return mapped ? *mapped : std::string();
}

std::optional<PayloadParams> payload_params(const std::vector<ir::Param>& params,
                                            std::span<const ir::RecordType> records) {
    PayloadParams out;
    if (params.empty()) {
        out.decl = "const tessera::ui::Event& event";
        out.types = "const tessera::ui::Event&";
        out.args = "event";
        out.names = {"event"};
        out.each_type = {out.types};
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
            if (payload != nullptr) {
                out.typed = true;
                type = "const tessera::ui::" + std::string(payload->cpp_type) + "&";
            } else {
                const auto record = std::find_if(
                    records.begin(), records.end(),
                    [&](const ir::RecordType& candidate) { return candidate.name == only.type; });
                if (record == records.end()) {
                    return std::nullopt;
                }
                out.typed = true;
                type = "const " + record->name + "&";
            }
        }
        out.decl = type + " " + name;
        out.types = type;
        out.args = name;
        out.names = {name};
        out.each_type = {type};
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
        out.each_type.push_back(type);
    }
    return out;
}

std::optional<std::string> payload_signature(const std::vector<ir::Param>& params, bool& typed,
                                             std::string& param_name,
                                             std::span<const ir::RecordType> records) {
    const std::optional<PayloadParams> parsed = payload_params(params, records);
    typed = false;
    param_name = "event";
    if (!parsed) {
        return std::nullopt;
    }
    typed = parsed->typed;
    param_name = parsed->args;
    return parsed->decl;
}

std::string callback_prop_type(std::string_view ir_type) {
    if (ir_type == "callback") {
        return "std::function<void()>";
    }
    if (const std::vector<std::string_view> values = ir::callback_param_types(ir_type);
        !values.empty()) {
        std::string types;
        for (const std::string_view value : values) {
            types += (types.empty() ? "" : ", ") +
                     std::string(value == "string" ? "std::string_view" : value);
        }
        return "std::function<void(" + types + ")>";
    }
    const PayloadRecord* payload = find_payload(ir_type);
    if (payload == nullptr) {
        return {};
    }
    return "std::function<void(const tessera::ui::" + std::string(payload->cpp_type) + "&)>";
}

} // namespace tessera::compiler::codegen::internal
