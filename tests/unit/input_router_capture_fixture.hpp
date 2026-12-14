// SPDX-License-Identifier: MIT
//
// Shared fixture shape for the InputRouter suites (input_router_tests.cpp and
// input_router_capture_tests.cpp): the Recorder node, the scripted pointer inputs and the
// expectation helper every check in both files uses. Split out at the source-size limit as part
// of issue #1704 (the PointerCancel pins grew input_router_tests past its baseline).

#pragma once

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace input_router_fixture {

using tessera::ui::Dirty;
using tessera::ui::Event;
using tessera::ui::EventPhase;
using tessera::ui::EventType;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Node;
using tessera::ui::style::has_state;
using tessera::ui::style::PseudoState;

inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "input_router: " << message << "\n";
    }
    return condition;
}

struct Recorder : Node {
    using Node::Node;

    void on_event(Event& event) override {
        log.push_back(std::to_string(id()) + ":" + type_name(event.type) + ":" +
                      phase_name(event.phase));
    }

    static const char* type_name(EventType type) {
        switch (type) {
        case EventType::PointerDown:
            return "down";
        case EventType::PointerUp:
            return "up";
        case EventType::PointerMove:
            return "move";
        case EventType::Wheel:
            return "wheel";
        case EventType::Text:
            return "text";
        case EventType::KeyDown:
            return "keydown";
        case EventType::KeyUp:
            return "keyup";
        case EventType::Focus:
            return "focus";
        case EventType::Blur:
            return "blur";
        case EventType::PointerOver:
            return "over";
        case EventType::PointerOut:
            return "out";
        case EventType::PointerEnter:
            return "enter";
        case EventType::PointerLeave:
            return "leave";
        case EventType::PointerCancel:
            return "cancel";
        case EventType::CompositionStart:
            return "composition-start";
        case EventType::CompositionUpdate:
            return "composition-update";
        case EventType::CompositionEnd:
            return "composition-end";
        case EventType::EditText:
            return "edit-text";
        case EventType::TextChange:
            return "text-change";
        case EventType::Click:
            return "click";
        default: // Scroll, VolumeKey and the animation events: never produced by this suite
            return "scroll";
        }
    }

    static const char* phase_name(EventPhase phase) {
        switch (phase) {
        case EventPhase::Capture:
            return "capture";
        case EventPhase::Target:
            return "target";
        case EventPhase::Bubble:
            return "bubble";
        }
        return "unknown";
    }

    std::vector<std::string> log;
};

inline InputEvent pointer(InputEventType type, float x, float y) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    return event;
}

inline InputEvent lifecycle(InputEventType type) {
    InputEvent event;
    event.type = type;
    return event;
}

inline InputEvent pointer_for(InputEventType type, float x, float y, std::uint32_t pointer_id) {
    InputEvent event = pointer(type, x, y);
    event.pointer_id = pointer_id;
    return event;
}

inline bool style_dirty(const Node& node) {
    return tessera::ui::has_flag(node.dirty(), Dirty::Style);
}

inline void clear_dirty(Node& root, Node& child) {
    root.clear_dirty(Dirty::All);
    child.clear_dirty(Dirty::All);
}

// Per-pointer capture: two independent pointers, interleaving, hand-off, removal and overflow.
// Defined in input_router_capture_tests.cpp.
bool per_pointer_capture();

} // namespace input_router_fixture
