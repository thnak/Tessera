// SPDX-License-Identifier: MIT

// The gesture event props on ordinary elements (issue #1328, docs/specs/jsx-intrinsics-v1/
// common-and-events.md section 4): onWheel takes the WheelEvent record, onDoubleClick the
// ClickEvent record and onLongPress the LongPressEvent record, each typed on the arrow
// parameter; a box-less Spacer rejects all three.

#include "lowering_nodes_test_util.hpp"

namespace {

using namespace lowering_nodes_test;

void test_on_wheel_lowers_with_typed_payload() {
    const auto fixture = parse(component("  const [dy, setDy] = useState<float>(0);\n",
                                         "<View onWheel={(e) => setDy(e.deltaY)}>\n"
                                         "  <Text>scroll</Text>\n"
                                         "</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "onWheel lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check_eq(root.events.at("onWheel"), "handler::1", "the View takes the wheel");
    check(result->component.handlers.size() == 1, "one handler record");
    if (result->component.handlers.size() == 1) {
        const ir::Handler& handler = result->component.handlers[0];
        check(handler.params.size() == 1 && handler.params[0].type == "WheelEvent",
              "the arrow parameter is typed by the WheelEvent payload");
        check(handler.actions.size() == 1 && expr_text(handler.actions[0].value.get()) ==
                                                 "{\"kind\":\"ref\",\"id\":\"e.deltaY\"}",
              "the handler reads the wheel delta");
    }
}

// `onLongPress` (issue #1328) takes the long-press record.
void test_on_long_press_lowers_with_typed_payload() {
    const auto fixture = parse(component("  const [d, setD] = useState<float>(0);\n",
                                         "<View onLongPress={(e) => setD(e.duration)}>\n"
                                         "  <Text>hold</Text>\n"
                                         "</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "onLongPress lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check_eq(root.events.at("onLongPress"), "handler::1", "the View takes the long press");
    check(result->component.handlers.size() == 1 &&
              result->component.handlers[0].params.size() == 1 &&
              result->component.handlers[0].params[0].type == "LongPressEvent",
          "the arrow parameter is typed by the LongPressEvent payload");
    const auto spacer = parse(component("  const [n, setN] = useState<int>(0);\n",
                                        "<Spacer grow={1} onLongPress={() => setN(1)} />"));
    check_eq(first_code(lower(*spacer)), "TESSERA_IR_UNKNOWN_PROP",
             "a Spacer has no node to long-press");
}

// Issue #1861: the six gesture props take the GestureEvent payload on View, Text, Button and
// Scroll; the capture forms are accepted on the same rows and every readable field is typed.
void test_gesture_props_and_capture_forms_lower() {
    const auto fixture = parse(component("  const [x, setX] = useState<float>(0);\n"
                                         "  const [v, setV] = useState<float>(0);\n"
                                         "  const [s, setS] = useState<float>(0);\n",
                                         "<View\n"
                                         "  onTap={(e) => setX(e.x)}\n"
                                         "  onDoubleTap={() => setX(1)}\n"
                                         "  onDrag={(e) => setV(e.velocityX)}\n"
                                         "  onSwipe={(e) => setV(e.velocityY)}\n"
                                         "  onPinch={(e) => setS(e.scale)}\n"
                                         "  onRotate={(e) => setS(e.rotation)}\n"
                                         ">\n"
                                         "  <Text>gestures</Text>\n"
                                         "</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "gesture props lower: " + describe_errors(*fixture, result));
    if (result) {
        const ir::Node& root = result->component.root;
        const std::string_view names[] = {"onTap",   "onDoubleTap", "onDrag",
                                          "onSwipe", "onPinch",     "onRotate"};
        for (const std::string_view name : names) {
            check(root.events.find(std::string(name)) != root.events.end(),
                  "the View takes " + std::string(name));
        }
        check(result->component.handlers.size() == 6, "six gesture handler records");
        std::size_t parameterised = 0;
        for (const ir::Handler& handler : result->component.handlers) {
            if (!handler.params.empty()) {
                ++parameterised;
                check(handler.params.size() == 1 && handler.params[0].type == "GestureEvent",
                      "every parameterised gesture handler is typed by GestureEvent");
            }
        }
        check(parameterised == 5,
              "the five handlers reading a field take the GestureEvent payload");
        check_eq(root.events.at("onPinch"), "handler::5", "onPinch is the fifth handler");
        if (result->component.handlers.size() == 6) {
            check_eq(expr_text(result->component.handlers[4].actions[0].value.get()),
                     "{\"kind\":\"ref\",\"id\":\"e.scale\"}", "onPinch reads e.scale");
            check_eq(expr_text(result->component.handlers[3].actions[0].value.get()),
                     "{\"kind\":\"ref\",\"id\":\"e.velocityY\"}", "onSwipe reads e.velocityY");
        }
    }

    const auto capture = parse(component(
        "  const [x, setX] = useState<float>(0);\n"
        "  const [s, setS] = useState<float>(0);\n",
        "<View onPinchCapture={(e) => setS(e.scale)} onDragCapture={() => setX(1)}>\n"
        "  <Button onTap={() => setX(2)} onRotateCapture={(e) => setS(e.rotation)}>go</Button>\n"
        "</View>"));
    const auto captured = lower(*capture);
    check(captured.has_value(), "capture forms lower: " + describe_errors(*capture, captured));
    if (captured) {
        const ir::Node& root = captured->component.root;
        check(root.events.contains("onPinchCapture") && root.events.contains("onDragCapture"),
              "the View takes the capture forms");
        check(root.children.size() == 1 && root.children[0].events.contains("onTap") &&
                  root.children[0].events.contains("onRotateCapture"),
              "the Button takes onTap and onRotateCapture");
        std::size_t parameterised = 0;
        for (const ir::Handler& handler : captured->component.handlers) {
            if (!handler.params.empty()) {
                ++parameterised;
                check(handler.params.size() == 1 && handler.params[0].type == "GestureEvent",
                      "a capture handler shares the GestureEvent payload");
            }
        }
        check(parameterised == 2, "both field-reading capture handlers take the gesture payload");
    }

    const auto scroll =
        parse(component("  const [x, setX] = useState<float>(0);\n",
                        "<Scroll onSwipe={() => setX(1)} onPinchCapture={() => setX(2)}>\n"
                        "  <View />\n"
                        "</Scroll>"));
    check(lower(*scroll).has_value(), "Scroll accepts the gesture props and capture forms");

    const auto spacer = parse(component("  const [x, setX] = useState<int>(0);\n",
                                        "<Spacer grow={1} onTap={() => setX(1)} />"));
    check_eq(first_code(lower(*spacer)), "TESSERA_IR_UNKNOWN_PROP",
             "a Spacer has no node for a gesture prop");
    const auto span = parse(component("  const [x, setX] = useState<int>(0);\n",
                                      "<Text>a<Text onTap={() => setX(1)}>b</Text></Text>"));
    check_eq(first_code(lower(*span)), "TESSERA_JSX_SPAN_ATTRIBUTE",
             "an inline span keeps onClick only");
}

// Q21 (issue #1861): React-only names stay rejected, with the mechanical replacement when the
// element has one; React drag-and-drop names do not suggest the gesture `onDrag`.
void test_q21_event_suggestions() {
    const auto mouse = parse(component("  const [x, setX] = useState<int>(0);\n",
                                       "<View onMouseDown={() => setX(1)} />"));
    const auto mouse_result = lower(*mouse);
    check(!mouse_result.has_value(), "onMouseDown stays rejected");
    if (!mouse_result.has_value() && !mouse_result.error().empty()) {
        const std::string& hint = mouse_result.error().front().suggestion;
        check(hint.find("onPointerDown") != std::string::npos,
              "onMouseDown carries the onPointerDown fix");
    }
    const auto input = parse(component("  const [x, setX] = useState<int>(0);\n",
                                       "<TextInput onInput={() => setX(1)} />"));
    const auto input_result = lower(*input);
    check(!input_result.has_value(), "onInput stays rejected");
    if (!input_result.has_value() && !input_result.error().empty()) {
        const std::string& hint = input_result.error().front().suggestion;
        check(hint.find("onChange") != std::string::npos, "onInput carries the onChange fix");
    }
    const auto drag = parse(component("  const [x, setX] = useState<int>(0);\n",
                                      "<View onDragStart={() => setX(1)} />"));
    const auto drag_result = lower(*drag);
    check(!drag_result.has_value(), "React drag-and-drop onDragStart stays rejected");
    if (!drag_result.has_value() && !drag_result.error().empty()) {
        check(drag_result.error().front().suggestion.empty(),
              "onDragStart does not suggest the gesture onDrag");
    }
}

} // namespace

int main() {
    test_on_wheel_lowers_with_typed_payload();
    test_on_long_press_lowers_with_typed_payload();
    test_gesture_props_and_capture_forms_lower();
    test_q21_event_suggestions();
    return finish("lowering gesture events tests");
}
