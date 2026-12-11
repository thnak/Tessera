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

} // namespace

int main() {
    test_on_wheel_lowers_with_typed_payload();
    test_on_long_press_lowers_with_typed_payload();
    return finish("lowering gesture events tests");
}
