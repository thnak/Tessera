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
namespace {

Node* next_scroll_container(Node& node) {
    Node* const parent = node.parent();
    return parent == nullptr ? nullptr : scroll_target(*parent);
}

// Applies one drag delta to the innermost container and chains the unconsumed remainder outward
// while `overscroll-behavior` is `auto` (scroll-and-gestures-v1 section 4). Only the last eligible
// container of the chain may stretch; `contain`/`none` stop at the edge.
void pan_delta_chain(Node& start, float dx, float dy, const ScrollPhysicsProfile& profile) {
    Node* container = &start;
    while (container != nullptr) {
        Node* const next = next_scroll_container(*container);
        const bool last = !allow_chain(*container) || next == nullptr;
        const ScrollRemainder left = scroll_continuous(*container, dx, dy, true, last, &profile);
        if (last || (left.dx == 0.0f && left.dy == 0.0f)) {
            break;
        }
        dx = left.dx;
        dy = left.dy;
        container = next;
    }
}

// Finds a held stretch on the pan chain (the last eligible container), if any.
Node* stretched_in_chain(Node& start) {
    for (Node* container = &start; container != nullptr;) {
        const ScrollMotion motion = container->scroll_motion();
        if (motion.stretch[0] != 0.0f || motion.stretch[1] != 0.0f) {
            return container;
        }
        if (!allow_chain(*container)) {
            break;
        }
        container = next_scroll_container(*container);
    }
    return nullptr;
}

void release_stretch_chain(Node& start) {
    for (Node* container = &start; container != nullptr;) {
        (void)release_overscroll(*container);
        if (!allow_chain(*container)) {
            break;
        }
        container = next_scroll_container(*container);
    }
}

} // namespace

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
            // Only touch and pen pan: a mouse drag never scrolls, as in a browser.
            slot->active = pressed != nullptr && pan_allowed && !blocked &&
                           event.pointer_kind != PointerKind::Mouse;
            // A selection-handle drag claims the pointer before scroll (G-02 of text-editing-v1):
            // the drag recognizer still wins the arena, but its scroll side is declined, so the
            // handle moves its endpoint instead of panning the content under it.
            if (router_.static_selection_handle_drag_active() ||
                router_.drag().claims_scroll(event.pointer_id)) {
                slot->active = false;
            }
            if (slot->active) {
                stop_fling_chain(*pressed); // a new touch catches a fling on the chain
            }
            break;
        }
        case GesturePhase::Changed: {
            if (slot == nullptr || !slot->active) {
                break;
            }
            if (blocked || router_.drag().claims_scroll(event.pointer_id)) {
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
            // Content follows the pointer, hence the opposite sign. The inner container consumes
            // first; the remainder chains to its scroll ancestor while `overscroll-behavior` is
            // `auto`, and only the last eligible container stretches.
            record_pan_sample(*slot, event);
            pan_delta_chain(*container, -step_x, -step_y, scroll_physics_);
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
                    pan_delta_chain(*container, -(event.dx - slot->last_dx),
                                    -(event.dy - slot->last_dy), scroll_physics_);
                    release_pan(*container, *slot, event.timestamp_s, scroll_physics_);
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
                    release_stretch_chain(*container);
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

void InputPump::release_pan(Node& container, const PanSlot& slot, double release_t,
                            const ScrollPhysicsProfile& profile) {
    // Content follows the pointer, so its velocity is the pointer's, negated.
    const PanVelocity pointer =
        pan_release_velocity({slot.samples.data(), slot.sample_count}, release_t);
    const float vx = -pointer.x;
    const float vy = -pointer.y;
    if (Node* const stretched = stretched_in_chain(container)) {
        // Beyond an edge there is no fling: the spring takes the part of the release velocity that
        // points further out, within the edge hand-off cap.
        const ScrollMotion motion = stretched->scroll_motion();
        const auto outward = [&profile](float stretch, float v) {
            return stretch != 0.0f && (v < 0.0f) == (stretch < 0.0f)
                       ? std::clamp(v, -profile.fling_edge_max_speed, profile.fling_edge_max_speed)
                       : 0.0f;
        };
        release_overscroll(*stretched, outward(motion.stretch[0], vx),
                           outward(motion.stretch[1], vy));
        return;
    }
    // Seed the fling on the first container of the chain that can scroll each velocity axis. An
    // axis the inner container cannot take continues outward while `overscroll-behavior` chains;
    // the container that takes it hands the momentum on if its fling reaches an edge.
    float pending_x = vx;
    float pending_y = vy;
    bool started = false;
    for (Node* current = &container; current != nullptr;) {
        const float take_x = current->scrollable_x() ? pending_x : 0.0f;
        const float take_y = current->scrollable_y() ? pending_y : 0.0f;
        if (take_x != 0.0f || take_y != 0.0f) {
            started = start_fling(*current, take_x, take_y, &profile) || started;
            if (take_x != 0.0f) {
                pending_x = 0.0f;
            }
            if (take_y != 0.0f) {
                pending_y = 0.0f;
            }
        }
        if ((pending_x == 0.0f && pending_y == 0.0f) || !allow_chain(*current)) {
            break;
        }
        current = next_scroll_container(*current);
    }
    if (!started) {
        (void)scroll_snap::settle(container); // a slow release rests on the nearest snap position
    }
}

void InputPump::clear_pan_slots() {
    pan_slots_ = {};
}

} // namespace tessera::ui
