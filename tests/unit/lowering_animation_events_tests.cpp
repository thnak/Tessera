// SPDX-License-Identifier: MIT

// The eight animation and transition event props (issue #1318, docs/specs/jsx-intrinsics-v1/
// common-and-events.md section 5): they lower like any other event row, typed by the
// AnimationEvent / TransitionEvent payload records, on every element with a scene node.

#include "lowering_nodes_test_util.hpp"
#include "tessera/compiler/ir/types.hpp"
#include "tessera/schema/intrinsics.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_nodes_test;

void test_all_eight_props_lower_on_a_view() {
    const auto fixture = parse(
        component("  const [n, setN] = useState<int>(0);\n",
                  "<View onAnimationStart={() => setN(1)} onAnimationIteration={() => setN(2)}\n"
                  "      onAnimationEnd={() => setN(3)} onAnimationCancel={() => setN(4)}\n"
                  "      onTransitionRun={() => setN(5)} onTransitionStart={() => setN(6)}\n"
                  "      onTransitionEnd={() => setN(7)} onTransitionCancel={() => setN(8)} />"));
    const auto result = lower(*fixture);
    check(result.has_value(), "the eight props lower: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    for (const char* name :
         {"onAnimationStart", "onAnimationIteration", "onAnimationEnd", "onAnimationCancel",
          "onTransitionRun", "onTransitionStart", "onTransitionEnd", "onTransitionCancel"}) {
        check(root.events.count(name) == 1, std::string("the IR carries ") + name);
    }
    check(result->component.handlers.size() == 8, "one handler record per prop");
}

void test_payload_records_type_the_parameter() {
    const auto fixture = parse(component("  const [t, setT] = useState<float>(0);\n"
                                         "  const [p, setP] = useState<string>(\"\");\n",
                                         "<View onAnimationEnd={(e) => setT(e.elapsedTime)}\n"
                                         "      onTransitionEnd={(e) => setP(e.propertyName)} />"));
    const auto result = lower(*fixture);
    check(result.has_value(), "payload members lower: " + describe_errors(*fixture, result));
    if (!result || result->component.handlers.size() != 2) {
        return;
    }
    const ir::Handler& animation = result->component.handlers[0];
    check(animation.params.size() == 1 && animation.params[0].type == "AnimationEvent",
          "onAnimationEnd takes an AnimationEvent");
    const ir::Handler& transition = result->component.handlers[1];
    check(transition.params.size() == 1 && transition.params[0].type == "TransitionEvent",
          "onTransitionEnd takes a TransitionEvent");
    check(ir::is_predeclared_record("AnimationEvent") &&
              ir::is_predeclared_record("TransitionEvent"),
          "both payload records are predeclared in the IR");
}

void test_setter_reference_receives_the_whole_record() {
    const auto fixture =
        parse(component("  const [last, setLast] = useState<AnimationEvent>(null);\n",
                        "<Text onAnimationEnd={setLast}>x</Text>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a setter reference lowers: " + describe_errors(*fixture, result));
    if (!result || result->component.handlers.size() != 1) {
        return;
    }
    const ir::Handler& setter = result->component.handlers[0];
    check(setter.actions.size() == 1, "one set action");
    if (setter.actions.size() == 1) {
        check_eq(expr_text(setter.actions[0].value.get()), "{\"kind\":\"ref\",\"id\":\"e\"}",
                 "AnimationEvent has no primary member: the setter gets the record");
    }
}

void test_boxless_elements_and_bad_forms_are_rejected() {
    const auto spacer = parse(component("  const [n, setN] = useState<int>(0);\n",
                                        "<Spacer grow={1} onAnimationEnd={() => setN(1)} />"));
    check_eq(first_code(lower(*spacer)), "TESSERA_IR_UNKNOWN_PROP", "a Spacer has no node");
    const auto boundary = parse(
        component("  const [n, setN] = useState<int>(0);\n",
                  "<ErrorBoundary fallback={<View />} onTransitionEnd={() => setN(1)}><View />"
                  "</ErrorBoundary>"));
    check_eq(first_code(lower(*boundary)), "TESSERA_IR_UNKNOWN_PROP", "no node for a boundary");
    const auto web_only = parse(component("  const [n, setN] = useState<int>(0);\n",
                                          "<View onAnimationFinish={() => setN(1)} />"));
    check_eq(first_code(lower(*web_only)), "TESSERA_IR_UNKNOWN_PROP", "an invented name");
    const auto two = parse(component("  const [n, setN] = useState<int>(0);\n",
                                     "<View onAnimationEnd={(a, b) => setN(1)} />"));
    check(!lower(*two).has_value(), "a handler takes at most one parameter");
}

const tessera::schema::EventRow* event_of(std::string_view element, std::string_view name) {
    const auto* row = tessera::schema::find_element(element);
    if (row == nullptr) {
        return nullptr;
    }
    for (const auto& event : row->events) {
        if (event.name == name) {
            return &event;
        }
    }
    return nullptr;
}

void test_schema_rows_on_every_box_element() {
    for (const char* element : {"View", "Text", "Button", "TextInput", "TextArea", "Image", "Path",
                                "Scroll", "VirtualList", "VirtualGrid", "CustomElement"}) {
        const auto* run = event_of(element, "onTransitionRun");
        const auto* end = event_of(element, "onAnimationEnd");
        check(run != nullptr && run->payload == "TransitionEvent",
              std::string(element) + " has onTransitionRun");
        check(end != nullptr && end->payload == "AnimationEvent",
              std::string(element) + " has onAnimationEnd");
    }
    check(event_of("Spacer", "onAnimationEnd") == nullptr &&
              event_of("ErrorBoundary", "onAnimationEnd") == nullptr,
          "box-less kinds have no animation events");
    check(tessera::schema::find_type_record("AnimationEvent") != nullptr &&
              tessera::schema::find_type_record("AnimationEvent")->fields.size() == 2 &&
              tessera::schema::find_type_record("TransitionEvent") != nullptr,
          "both payload records exist");
}

} // namespace

int main() {
    test_schema_rows_on_every_box_element();
    test_all_eight_props_lower_on_a_view();
    test_payload_records_type_the_parameter();
    test_setter_reference_receives_the_whole_record();
    test_boxless_elements_and_bad_forms_are_rejected();
    return finish("lowering animation events tests");
}
