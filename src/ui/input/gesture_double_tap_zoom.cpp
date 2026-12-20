// SPDX-License-Identifier: MIT

// Built-in double-tap zoom (part of the InputPump gesture pipeline, issue #1861): a DoubleTap
// claim whose press target sits in a zoomable scroll container toggles between the neutral scale
// and the double-tap step about the tap point. The scene gesture dispatch has already run, so
// `gesture_blocked_` carries a handler's prevent_default and the `touch-action` chain is checked
// here exactly as pinch delivery does.

#include "gesture_internal.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll_zoom.hpp"

#include <cstddef>

namespace tessera::ui {

void InputPump::apply_gesture_double_tap(Node& root) {
    const std::span<const GestureEvent> events = gesture_arena_.events();
    for (std::size_t index = 0; index < events.size(); ++index) {
        const GestureEvent& event = events[index];
        if (event.kind != GestureKind::DoubleTap || event.phase != GesturePhase::Ended) {
            continue;
        }
        // A mouse double-click is a selection/edit gesture, not a zoom: the built-in zoom follows
        // the touch/pen semantics of the gesture spec.
        if (event.pointer_kind == PointerKind::Mouse) {
            continue;
        }
        // `touch-action` gates the default exactly like pinch; `manipulation` (pan-x pan-y) thus
        // suppresses double-tap zoom, matching the CSS behaviour.
        if (!style::touch_action_allows_pinch(
                detail::effective_touch_action(root, event.target_id))) {
            continue;
        }
        if (index < gesture_blocked_.size() && gesture_blocked_[index]) {
            continue; // a scene onDoubleTap handler prevented the default
        }
        Node* const container = detail::zoom_target_for_id(root, event.target_id);
        if (container == nullptr || !container->zoomable()) {
            continue;
        }
        float focus_x = 0.0f;
        float focus_y = 0.0f;
        if (!detail::local_point(*container, event.x, event.y, focus_x, focus_y)) {
            continue;
        }
        (void)start_scroll_zoom_animation(*container, double_tap_zoom_target(*container), focus_x,
                                          focus_y, reduced_motion_);
    }
}

} // namespace tessera::ui
