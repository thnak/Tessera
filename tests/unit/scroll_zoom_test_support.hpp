// SPDX-License-Identifier: MIT

#pragma once

// Shared fixture for the Scroll built-in zoom tests (issue #1861): a scene with one zoomable
// container and a touch-input harness over `InputPump`, plus the failure formatting both test
// executables use. Header-only so the pinch and double-tap tests never compile a source twice.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/gesture.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_zoom.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace tessera::testing::scroll_zoom_fixture {

using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::GestureEvent;
using tessera::ui::GestureKind;
using tessera::ui::GesturePhase;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputPump;
using tessera::ui::Node;
using tessera::ui::PointerKind;

inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_zoom: " << message << "\n";
    }
    return condition;
}

inline bool near(float lhs, float rhs) {
    return std::fabs(lhs - rhs) <= 0.001f;
}

// A 200x200 root holding a 100x100 scroll container at (10,10) with 100x300 content, and a hit
// target at the container's top-left area.
struct ZoomScene {
    explicit ZoomScene(bool zoomable = true) {
        root.set_bounds({0, 0, 200, 200});
        auto container_owner = std::make_unique<Node>(2);
        container = container_owner.get();
        container->set_bounds({10, 10, 100, 100});
        container->set_scrollable_y(true);
        container->set_content_size(100.0f, 300.0f);
        if (zoomable) {
            container->set_zoomable(true);
        }
        root.add_child(std::move(container_owner));

        auto child_owner = std::make_unique<Node>(3);
        child = child_owner.get();
        child->set_bounds({0, 0, 40, 40});
        container->add_child(std::move(child_owner));
    }

    Node root{1};
    Node* container = nullptr;
    Node* child = nullptr;
};

inline InputEvent pointer_event(InputEventType type, float x, float y, double timestamp_s,
                                std::uint32_t pointer_id, PointerKind kind = PointerKind::Touch) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.timestamp_s = timestamp_s;
    event.pointer_id = pointer_id;
    event.pointer_kind = kind;
    event.is_primary = true;
    return event;
}

struct Harness {
    Harness() {
        pump.enable_gestures();
        pump.set_gesture_callback(&collect, &gestures);
    }

    static void collect(void* user, const GestureEvent& event) {
        static_cast<std::vector<GestureEvent>*>(user)->push_back(event);
    }

    void feed(Node& root, const InputEvent& event) {
        pump.queue().push(event);
        pump.pump(root, loop);
    }

    [[nodiscard]] std::size_t pinch_events(GesturePhase phase) const {
        std::size_t count = 0;
        for (const GestureEvent& event : gestures) {
            if (event.kind == GestureKind::Pinch && event.phase == phase) {
                ++count;
            }
        }
        return count;
    }

    [[nodiscard]] std::size_t double_taps() const {
        std::size_t count = 0;
        for (const GestureEvent& event : gestures) {
            if (event.kind == GestureKind::DoubleTap) {
                ++count;
            }
        }
        return count;
    }

    ManualClock clock;
    RuntimeLoop loop{clock};
    InputPump pump;
    std::vector<GestureEvent> gestures;
};

// Two touch taps inside the double-tap window and slop. The second release is the DoubleTap the
// built-in default consumes; timestamps come from the script, never a wall clock.
inline void feed_double_tap(Harness& harness, Node& root, float x, float y, double start_t) {
    harness.feed(root, pointer_event(InputEventType::PointerDown, x, y, start_t, 1));
    harness.feed(root, pointer_event(InputEventType::PointerUp, x, y, start_t + 0.02, 1));
    harness.feed(root, pointer_event(InputEventType::PointerDown, x, y, start_t + 0.1, 1));
    harness.feed(root, pointer_event(InputEventType::PointerUp, x, y, start_t + 0.12, 1));
}

// Steps the double-tap animation to rest; true when it was still active after the last step.
inline bool run_zoom_animation(Node& node) {
    bool active = true;
    for (int i = 0; i < 40 && active; ++i) {
        active = tessera::ui::advance_scroll_zoom_animation(node, 1.0 / 60.0);
    }
    return active;
}

} // namespace tessera::testing::scroll_zoom_fixture
