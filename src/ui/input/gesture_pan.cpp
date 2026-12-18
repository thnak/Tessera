// SPDX-License-Identifier: MIT

// Gesture pan-to-scroll default and release (part of the InputPump gesture pipeline, issue #1861):
// moved out of input_pump.cpp so both translation units stay under the source-size limit. The
// per-event `gesture_blocked_` flag is set by the scene gesture dispatch before this runs.

#include "gesture_internal.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace tessera::ui {

void InputPump::apply_gesture_pan(Node& root) {
    const std::span<const GestureEvent> events = gesture_arena_.events();
    for (std::size_t event_index = 0; event_index < events.size(); ++event_index) {
        const GestureEvent& event = events[event_index];
        // A fast drag is claimed as a swipe and carries the same cumulative deltas, so both pan:
        // without this a quick flick would scroll nothing and could never fling.
        if (event.kind != GestureKind::Drag && event.kind != GestureKind::Swipe) {
            continue;
        }
        // Issue #1861: a scene gesture handler's prevent_default suppresses the default pan for
        // this event (and stops an active pan when it arrives mid-drag).
        const bool blocked = event_index < gesture_blocked_.size() && gesture_blocked_[event_index];
        PanSlot* slot = nullptr;
        for (PanSlot& candidate : pan_slots_) {
            if (candidate.active && candidate.pointer_id == event.pointer_id) {
                slot = &candidate;
                break;
            }
        }
        switch (event.phase) {
        case GesturePhase::Began: {
            if (slot == nullptr) {
                for (PanSlot& candidate : pan_slots_) {
                    if (!candidate.active) {
                        slot = &candidate;
                        break;
                    }
                }
            }
            if (slot == nullptr) {
                // Bounded slots exhausted: this drag stays with the other consumers.
                continue;
            }
            slot->pointer_id = event.pointer_id;
            slot->target_id = event.target_id;
            slot->last_dx = event.dx;
            slot->last_dy = event.dy;
            // Only a press over a scroll container turns the drag into scroll. The arena claims the
            // drag regardless (it has no scene knowledge), so a non-scrollable press still reaches
            // pointer handlers and the gesture callback; only the scroll side is declined.
            slot->sample_count = 0;
            record_pan_sample(*slot, event);
            Node* const pressed = scroll_target_for_id(root, event.target_id);
            // `touch-action` on the hit node or any ancestor decides whether the browser-style
            // scroll pan is permitted. The dominant axis of the movement that crossed the drag
            // threshold picks the direction check; once the pan starts it may move in any
            // direction (the Pointer Events rule). A refused direction still reaches the gesture
            // callback and pointer handlers; only the scroll side is declined.
            const style::TouchAction allowed =
                detail::effective_touch_action(root, event.target_id);
            const bool horizontal = std::fabs(event.dx) >= std::fabs(event.dy);
            const bool pan_allowed =
                horizontal ? style::touch_action_allows_horizontal(allowed, event.dx > 0.0f)
                           : style::touch_action_allows_vertical(allowed, event.dy > 0.0f);
            slot->active = pressed != nullptr && pan_allowed && !blocked;
            // A selection-handle drag claims the pointer before scroll (G-02 of text-editing-v1):
            // the drag recognizer still wins the arena, but its scroll side is declined, so the
            // handle moves its endpoint instead of panning the content under it.
            if (router_.static_selection_handle_drag_active()) {
                slot->active = false;
            }
            if (slot->active) {
                stop_fling(*pressed); // a new touch catches a fling where it is
            }
            break;
        }
        case GesturePhase::Changed: {
            if (slot == nullptr || !slot->active) {
                break;
            }
            if (blocked) {
                slot->active = false;
                break;
            }
            Node* const container = scroll_target_for_id(root, slot->target_id);
            if (container == nullptr) {
                // The pressed subtree was removed; stop the pan instead of dereferencing it.
                slot->active = false;
                break;
            }
            const float step_x = event.dx - slot->last_dx;
            const float step_y = event.dy - slot->last_dy;
            slot->last_dx = event.dx;
            slot->last_dy = event.dy;
            // Gesture dx/dy are cumulative from the press point, so scroll by the increment.
            // Content follows the pointer, hence the opposite sign. The offset clamps every move;
            // what the pointer pulls past an edge stretches it (when the container allows), and the
            // claim is kept (no chaining in this slice).
            record_pan_sample(*slot, event);
            (void)scroll_continuous(*container, -step_x, -step_y, true);
            break;
        }
        case GesturePhase::Ended: {
            if (slot == nullptr) {
                break;
            }
            if (slot->active && !blocked) {
                // Apply the tail of the drag (the pointer may have moved since the last move
                // event), then let go: a stretched edge springs back, anything else flings with
                // the velocity of the last 100 ms (interaction-defaults-v1 section 7.3).
                if (Node* const container = scroll_target_for_id(root, slot->target_id)) {
                    (void)scroll_continuous(*container, -(event.dx - slot->last_dx),
                                            -(event.dy - slot->last_dy), true);
                    release_pan(*container, *slot, event.timestamp_s);
                }
            }
            slot->active = false;
            slot->pointer_id = 0;
            slot->target_id = 0;
            break;
        }
        case GesturePhase::Canceled: {
            if (slot != nullptr) {
                // Cancellation stops the scroll; a stretched edge still springs back.
                if (Node* const container = scroll_target_for_id(root, slot->target_id)) {
                    release_overscroll(*container);
                }
                slot->active = false;
                slot->pointer_id = 0;
                slot->target_id = 0;
            }
            break;
        }
        }
    }
}

void InputPump::release_pan(Node& container, const PanSlot& slot, double release_t) {
    // Content follows the pointer, so its velocity is the pointer's, negated.
    const PanVelocity pointer =
        pan_release_velocity({slot.samples.data(), slot.sample_count}, release_t);
    const float vx = -pointer.x;
    const float vy = -pointer.y;
    const ScrollMotion motion = container.scroll_motion();
    if (motion.stretch[0] != 0.0f || motion.stretch[1] != 0.0f) {
        // Beyond an edge there is no fling: the spring takes the part of the release velocity that
        // points further out, within the edge hand-off cap.
        const auto outward = [](float stretch, float v) {
            return stretch != 0.0f && (v < 0.0f) == (stretch < 0.0f)
                       ? std::clamp(v, -kFlingEdgeMaxSpeed, kFlingEdgeMaxSpeed)
                       : 0.0f;
        };
        release_overscroll(container, outward(motion.stretch[0], vx),
                           outward(motion.stretch[1], vy));
        return;
    }
    if (!start_fling(container, vx, vy)) {
        (void)scroll_snap::settle(container); // a slow release rests on the nearest snap position
    }
}

void InputPump::clear_pan_slots() {
    pan_slots_ = {};
}

} // namespace tessera::ui
