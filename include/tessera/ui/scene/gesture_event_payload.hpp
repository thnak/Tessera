// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/gesture.hpp"
#include "tessera/ui/scene/event.hpp"

#include <string_view>
#include <type_traits>

// The GestureEvent payload record (docs/specs/scroll-and-gestures-v1.md section 5.3,
// docs/specs/jsx-intrinsics-v1/common-and-events.md section 2; issue #1861). Split from
// event_payloads.hpp to keep that table under the source-size limit; event_payloads.hpp includes
// this header so generated handlers see the record through one include.

namespace tessera::ui {

// Gesture payload (EventType::Tap/DoubleTap/Drag/Swipe/Pinch/Rotate, issue #1861): position x/y in
// the bound node's box space (like PointerEvent), velocity in logical px/s, pinch scale and
// rotation in radians. The phase converts to the lowercase `"began" | "changed" | "ended" |
// "canceled"` schema union and pointerKind to the pointer union via the helpers below.
struct GestureEventInfo {
    GesturePhase phase = GesturePhase::Ended;
    float x = 0.0f;
    float y = 0.0f;
    float velocity_x = 0.0f;
    float velocity_y = 0.0f;
    float scale = 1.0f;
    float rotation = 0.0f;
    PointerKind pointer_kind = PointerKind::Mouse;
};

inline std::string_view gesture_phase_name(GesturePhase phase) {
    switch (phase) {
    case GesturePhase::Began:
        return "began";
    case GesturePhase::Changed:
        return "changed";
    case GesturePhase::Ended:
        return "ended";
    case GesturePhase::Canceled:
        return "canceled";
    }
    return "ended";
}

inline std::string_view pointer_kind_name(PointerKind kind) {
    switch (kind) {
    case PointerKind::Mouse:
        return "mouse";
    case PointerKind::Touch:
        return "touch";
    case PointerKind::Pen:
        return "pen";
    }
    return "mouse";
}

inline GestureEventInfo gesture_event_info(const Event& event) {
    GestureEventInfo info;
    info.x = event.x;
    info.y = event.y;
    info.pointer_kind = event.pointer_kind;
    if (event.gesture != nullptr) {
        const GestureEvent& gesture = *event.gesture;
        info.phase = gesture.phase;
        info.velocity_x = gesture.velocity_x;
        info.velocity_y = gesture.velocity_y;
        info.scale = gesture.scale;
        info.rotation = gesture.rotation;
    }
    return info;
}

static_assert(std::is_trivially_copyable_v<GestureEventInfo>);

} // namespace tessera::ui
