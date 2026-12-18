// SPDX-License-Identifier: MIT

// Gesture prop codegen (issue #1861, docs/specs/scroll-and-gestures-v1.md section 5.3): the six
// gesture EventTypes bind through the generic adapter, capture forms install with
// bind_capture_event, the handler parameter is GestureEventInfo and every readable payload field
// maps to its C++ expression.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace {

namespace ir = tessera::compiler::ir;
namespace codegen = tessera::compiler::codegen;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

ir::Handler gesture_handler(std::string id, std::string state, std::string ref) {
    ir::Handler handler;
    handler.id = std::move(id);
    handler.params.push_back({"e", "GestureEvent"});
    ir::Action set;
    set.kind = ir::ActionKind::Set;
    set.target = std::move(state);
    set.value = ir::make_ref(std::move(ref));
    handler.actions.push_back(std::move(set));
    return handler;
}

ir::IrModule gesture_module() {
    ir::IrModule module;
    module.name = "demo";
    ir::Component component;
    component.id = "comp::Gestures";
    component.component_id = "1";
    component.name = "Gestures";
    component.state.push_back({"state::speed", "speed", "double", ir::make_literal(0.0)});
    component.state.push_back({"state::zoom", "zoom", "double", ir::make_literal(1.0)});
    component.state.push_back({"state::phase", "phase", "string", ir::make_literal("")});
    component.state.push_back({"state::kind", "kind", "string", ir::make_literal("")});
    component.handlers.push_back(gesture_handler("handler::1", "state::speed", "e.velocityX"));
    component.handlers.push_back(gesture_handler("handler::2", "state::zoom", "e.scale"));
    component.handlers.push_back(gesture_handler("handler::3", "state::phase", "e.phase"));
    component.handlers.push_back(gesture_handler("handler::4", "state::kind", "e.pointerKind"));
    ir::Node root;
    root.kind = ir::NodeKind::View;
    root.id = "node::1";
    root.events["onDrag"] = "handler::1";
    root.events["onPinchCapture"] = "handler::2";
    root.events["onTap"] = "handler::3";
    root.events["onRotateCapture"] = "handler::4";
    component.root = std::move(root);
    module.components.push_back(std::move(component));
    return module;
}

bool test_gesture_props_generate() {
    const auto result = codegen::generate(gesture_module(), {}, std::nullopt);
    check(result.has_value(), "gesture props generate");
    if (!result) {
        tessera::testing::err() << "  error: " << result.error().front() << "\n";
        return false;
    }
    const std::string& text = (*result)[0].text;
    check(contains(text, "->bind_event(tessera::ui::EventType::Drag, "),
          "onDrag binds EventType::Drag");
    check(contains(text, "->bind_event(tessera::ui::EventType::Tap, "),
          "onTap binds EventType::Tap");
    check(contains(text, "->bind_capture_event(tessera::ui::EventType::Pinch, "),
          "onPinchCapture binds EventType::Pinch in the capture phase");
    check(contains(text, "->bind_capture_event(tessera::ui::EventType::Rotate, "),
          "onRotateCapture binds EventType::Rotate in the capture phase");
    check(contains(text, "void handler_1(const tessera::ui::GestureEventInfo& e);"),
          "the handler parameter is GestureEventInfo");
    check(contains(text, "component->handler_1(tessera::ui::gesture_event_info(event));"),
          "the adapter converts through gesture_event_info");
    check(contains(text, "e.velocity_x"), "velocityX maps to velocity_x");
    check(contains(text, "e.scale"), "scale maps to scale");
    check(contains(text, "std::string(tessera::ui::gesture_phase_name(e.phase))"),
          "phase maps to the lowercase string union");
    check(contains(text, "std::string(tessera::ui::pointer_kind_name(e.pointer_kind))"),
          "pointerKind maps to the pointer string union");
    return true;
}

} // namespace

int main() {
    if (!test_gesture_props_generate()) {
        return 1;
    }
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen gesture props tests passed\n";
    return 0;
}
