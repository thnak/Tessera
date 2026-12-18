// SPDX-License-Identifier: MIT

#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"
#include "tessera/ui/style/touch_action.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace tessera::ui {
namespace {

// Resolves a gesture target id against the scene (issue #1327): the arena stamps the deepest hit
// node at PointerDown and never dereferences it, so a removed subtree resolves to nothing.
// The spec's effective touch-action of the gesture target: the intersection of every node's own
// mask from the deepest hit node up to the root. Not inherited, so a descendant keeps its value
// while an ancestor's restriction still applies. A missing id resolves to `auto` (unrestricted).
style::TouchAction effective_touch_action(Node& root, std::uint64_t target_id) {
    style::TouchAction mask = style::kTouchActionAuto;
    for (Node* node = find_node_by_id(root, static_cast<NodeId>(target_id)); node != nullptr;
         node = node->parent()) {
        mask = mask & node->touch_action();
    }
    return mask;
}

Node* find_node_for_context_menu(Node& node, NodeId id) {
    if (id == 0) {
        return nullptr;
    }
    if (node.id() == id) {
        return &node;
    }
    for (const auto& child : node.live_children()) {
        if (Node* found = find_node_for_context_menu(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

InputPump::InputPump(InputPumpConfig config)
    : config_(config),
      queue_(config.queue_capacity),
      sampler_(config.max_events_per_tick) {
    if (config_.max_events_per_tick == 0) {
        throw std::invalid_argument("input pump max_events_per_tick must be greater than zero");
    }
}

InputPumpStats InputPump::pump(Node& root, runtime::RuntimeLoop& loop) {
    InputPumpStats stats;
    fired_count_ = 0;
    gesture_root_ = &root;

    sampler_.sample(queue_, config_.max_events_per_tick);
    for (const InputEvent& event : sampler_.events()) {
        ++stats.consumed;
        if (pointer_observer_ != nullptr && (event.type == InputEventType::PointerDown ||
                                             event.type == InputEventType::PointerUp)) {
            pointer_observer_(pointer_observer_user_, event);
        }
        if (input_filter_ != nullptr && input_filter_(input_filter_user_, root, event)) {
            // Swallowed before dispatch: it counts as handled, and the arena never sees it.
            ++stats.dispatched;
            continue;
        }
        const InputDispatchResult result = router_.dispatch(root, event);
        if (result.accelerator_fired != kInvalidBindingId) {
            if (fired_count_ < fired_.size()) {
                fired_[fired_count_++] = result.accelerator_fired;
            } else {
                ++dropped_accelerators_;
            }
        }
        if (result.dispatched) {
            ++stats.dispatched;
        } else {
            ++stats.dropped;
        }
        if (gestures_enabled_) {
            // One arena feed per dispatched input event, in queue order. The target id is only
            // meaningful (and only stored) for PointerDown; the arena ignores it otherwise.
            gesture_arena_.process(event, static_cast<std::uint64_t>(result.target_id));
            // Scroll handoff runs before the callback so observers see the post-scroll offsets.
            apply_gesture_pan(root);
            apply_context_menu_long_press(root);
            deliver_gestures();
        }
        // Issue #1327: a surviving pointer/keyboard request reaches the app host here, in queue
        // order, before the next event is dispatched.
        if (result.context_menu_requested && context_menu_hook_ != nullptr) {
            context_menu_hook_(context_menu_user_, root, result);
        }
    }
    stats.overflowed = queue_.overflowed();

    total_.consumed += stats.consumed;
    total_.dispatched += stats.dispatched;
    total_.dropped += stats.dropped;
    total_.overflowed = total_.overflowed || stats.overflowed;

    if (stats.consumed > 0 && post_dispatch_ != nullptr) {
        post_dispatch_(post_dispatch_user_, router_, fired_accelerators());
    }
    if (stats.consumed > 0) {
        loop.request_frame();
    }
    return stats;
}

void InputPump::enable_gestures(const GestureConfig& config) {
    gesture_arena_.set_config(config);
    if (gestures_enabled_) {
        return;
    }
    // Registration order is the v1 priority: a held contact becomes a long press before the tap
    // fallthrough, a two-pointer gesture claims both contacts before single-pointer drag/swipe
    // (its handlers ignore a lone pointer), and a fast swipe wins over a plain drag.
    gesture_arena_.add(long_press_recognizer_);
    gesture_arena_.add(tap_recognizer_);
    gesture_arena_.add(pinch_rotate_recognizer_);
    gesture_arena_.add(swipe_recognizer_);
    gesture_arena_.add(drag_recognizer_);
    gestures_enabled_ = true;
}

void InputPump::set_gesture_callback(GestureCallback callback, void* user) {
    gesture_callback_ = callback;
    gesture_user_ = user;
}

void InputPump::tick(double timestamp_s) {
    if (!gestures_enabled_) {
        return;
    }
    // Time-driven recognizers only (for example long press); a drag emits on pointer moves, which
    // pump() feeds with the scene root available for the scroll handoff. The root is not known
    // here, so a long-press claimed on a tick reaches the gesture callback only; `pump` is where
    // the request is translated (the app path pumps every frame while a contact is held).
    gesture_arena_.tick(timestamp_s);
    deliver_gestures();
}

void InputPump::apply_context_menu_long_press(Node& root) {
    if (context_menu_hook_ == nullptr) {
        return;
    }
    for (const GestureEvent& gesture : gesture_arena_.events()) {
        // Only a won long-press asks for a menu: Began is the claim, and the arena has already
        // decided between the menu and a drag by claiming (scroll-and-gestures section 5), so
        // selection handles downstream never see a loser.
        if (gesture.kind != GestureKind::LongPress || gesture.phase != GesturePhase::Began) {
            continue;
        }
        // Resolve the press target itself (not its scroller): the id is the deepest hit node.
        Node* target = find_node_for_context_menu(root, static_cast<NodeId>(gesture.target_id));
        if (target == nullptr) {
            continue;
        }
        Event event;
        event.type = EventType::ContextMenu;
        event.keyboard_triggered = false;
        event.button = PointerButton::Right;
        event.pointer_id = gesture.pointer_id;
        event.x = gesture.x;
        event.y = gesture.y;
        // The scene point a handler anchors a menu at, preserved across the node-space mapping
        // generated bindings receive (issue #1327).
        event.scene_x = gesture.x;
        event.scene_y = gesture.y;
        event.timestamp_s = gesture.timestamp_s;
        (void)dispatch_event_to(*target, event);
        if (!event.prevent_default && !event.handled) {
            InputDispatchResult result;
            result.dispatched = true;
            result.type = EventType::ContextMenu;
            result.target = target;
            result.target_id = target->id();
            result.context_menu_requested = true;
            result.context_menu_target = target;
            result.context_menu_keyboard = false;
            result.context_menu_x = gesture.x;
            result.context_menu_y = gesture.y;
            context_menu_hook_(context_menu_user_, root, result);
        }
    }
}

void InputPump::deliver_gestures() {
    for (const GestureEvent& event : gesture_arena_.events()) {
        // `touch-action` also gates pinch/rotate: the chain from the press target must include
        // `pinch-zoom`. The arena still claimed the two pointers (it has no scene knowledge); the
        // events are simply not delivered, so no built-in or app zoom starts.
        if ((event.kind == GestureKind::Pinch || event.kind == GestureKind::Rotate) &&
            gesture_root_ != nullptr &&
            !style::touch_action_allows_pinch(
                effective_touch_action(*gesture_root_, event.target_id))) {
            continue;
        }
        // The scene LongPress dispatch runs before the callback so observers see the post-dispatch
        // scene (the same order as the scroll handoff in pump()).
        if (event.kind == GestureKind::LongPress && event.phase == GesturePhase::Began) {
            // Static-text word selection (issue #1326 tail): a long press on selectable text
            // selects the word under the point through the same bridge press path a double-click
            // uses. It runs before the scene event so an `onLongPress` handler observes the
            // selection already installed; it is independent of whether such a handler exists.
            if (gesture_root_ != nullptr) {
                router_.static_selection_long_press(*gesture_root_, event.pointer_id, event.x,
                                                    event.y, event.pointer_kind);
            }
            dispatch_long_press(event);
        }
        if (gesture_callback_ != nullptr) {
            gesture_callback_(gesture_user_, event);
        }
    }
}

bool InputPump::chain_has_long_press_binding(const Node& target) {
    for (const Node* node = &target; node != nullptr; node = node->parent()) {
        if (node->has_event_binding(EventType::LongPress)) {
            return true;
        }
    }
    return false;
}

void InputPump::dispatch_long_press(const GestureEvent& gesture) {
    if (gesture_root_ == nullptr || gesture.target_id == 0) {
        return;
    }
    Node* const target = find_node_by_id(*gesture_root_, gesture.target_id);
    if (target == nullptr || !chain_has_long_press_binding(*target)) {
        // Removed subtree or no LongPress handler on the chain: the gesture callback alone sees
        // it (and a future context-menu translation may claim it, issue #1327).
        return;
    }
    Event event;
    event.type = EventType::LongPress;
    event.x = gesture.x;
    event.y = gesture.y;
    event.button = gesture.button;
    event.pointer_id = gesture.pointer_id;
    event.pointer_kind = gesture.pointer_kind;
    event.timestamp_s = gesture.timestamp_s;
    event.is_primary = gesture.is_primary;
    event.modifiers = gesture.modifiers;
    const double held = gesture.timestamp_s - gesture.down_timestamp_s;
    event.hold_duration_s = held > 0.0 ? static_cast<float>(held) : 0.0f;
    (void)dispatch_event_to(*target, event);
}

void InputPump::record_pan_sample(PanSlot& slot, const GestureEvent& event) {
    if (slot.sample_count == slot.samples.size()) {
        std::copy(slot.samples.begin() + 1, slot.samples.end(), slot.samples.begin());
        --slot.sample_count;
    }
    slot.samples[slot.sample_count++] = {event.timestamp_s, event.dx, event.dy};
}

void InputPump::apply_gesture_pan(Node& root) {
    for (const GestureEvent& event : gesture_arena_.events()) {
        // A fast drag is claimed as a swipe and carries the same cumulative deltas, so both pan:
        // without this a quick flick would scroll nothing and could never fling.
        if (event.kind != GestureKind::Drag && event.kind != GestureKind::Swipe) {
            continue;
        }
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
            const style::TouchAction allowed = effective_touch_action(root, event.target_id);
            const bool horizontal = std::fabs(event.dx) >= std::fabs(event.dy);
            const bool pan_allowed =
                horizontal ? style::touch_action_allows_horizontal(allowed, event.dx > 0.0f)
                           : style::touch_action_allows_vertical(allowed, event.dy > 0.0f);
            slot->active = pressed != nullptr && pan_allowed;
            // A selection-handle drag claims the pointer before scroll (G-02 of text-editing-v1):
            // the drag recognizer still wins the arena, but its scroll side is declined, so the
            // handle moves its endpoint instead of panning the content under it.
            if (router_.static_selection_handle_drag_active()) {
                slot->active = false;
            }
            if (pressed != nullptr && pan_allowed) {
                stop_fling(*pressed); // a new touch catches a fling where it is
            }
            break;
        }
        case GesturePhase::Changed: {
            if (slot == nullptr || !slot->active) {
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
            if (slot->active) {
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

void InputPump::reset() {
    InputEvent event;
    while (queue_.pop(event)) {
    }
    queue_.clear_overflow();
    sampler_.sample(queue_);
    router_.reset();
    fired_count_ = 0;
    gesture_root_ = nullptr;
    gesture_arena_.reset();
    clear_pan_slots();
}

} // namespace tessera::ui
