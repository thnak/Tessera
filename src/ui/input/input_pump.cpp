// SPDX-License-Identifier: MIT

#include "gesture_internal.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"
#include "tessera/ui/style/layout/touch_action.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace tessera::ui {
namespace {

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

bool gesture_event_type(GestureKind kind, EventType& type) {
    switch (kind) {
    case GestureKind::Tap:
        type = EventType::Tap;
        return true;
    case GestureKind::DoubleTap:
        type = EventType::DoubleTap;
        return true;
    case GestureKind::Drag:
        type = EventType::Drag;
        return true;
    case GestureKind::Swipe:
        type = EventType::Swipe;
        return true;
    case GestureKind::Pinch:
        type = EventType::Pinch;
        return true;
    case GestureKind::Rotate:
        type = EventType::Rotate;
        return true;
    case GestureKind::LongPress:
        return false;
    }
    return false;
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
        // Escape cancels a drag before it may close the overlay the drag is in.
        const bool cancels_drag = router_.drag().dragging() &&
                                  event.type == InputEventType::KeyDown &&
                                  event.key == key::kEscape;
        if (!cancels_drag && input_filter_ != nullptr &&
            input_filter_(input_filter_user_, root, event)) {
            // Swallowed before dispatch: it counts as handled, and the arena never sees it.
            ++stats.dispatched;
            continue;
        }
        InputDispatchResult result;
        if (event.type == InputEventType::FileDrop) {
            FileList files = queue_.take_files(event.device_id);
            filter_files(files);
            result = router_.dispatch_file_drop(root, event, std::move(files));
        } else {
            result = router_.dispatch(root, event);
        }
        if (result.accelerator_fired != kInvalidBindingId) {
            record_fired(result.accelerator_fired);
        }
        collect_drag_fired();
        if (result.dispatched) {
            ++stats.dispatched;
        } else {
            ++stats.dropped;
        }
        if (gestures_enabled_) {
            // One arena feed per dispatched input event, in queue order. The target id is only
            // meaningful (and only stored) for PointerDown; the arena ignores it otherwise.
            gesture_arena_.process(event, static_cast<std::uint64_t>(result.target_id));
            // Issue #1861: scene gesture handlers run before the pan default so prevent_default
            // can suppress the scroll; the callback still sees the post-scroll offsets.
            dispatch_gesture_scene(root);
            apply_gesture_pan(root);
            apply_gesture_pinch(root);
            apply_gesture_double_tap(root);
            apply_drag_long_press(root);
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

    // A drag near a scroll edge keeps scrolling with no input, and a waiting touch press keeps the
    // loop ticking until its long press.
    const bool scrolling = router_.drag().step(root, loop.now_seconds());
    collect_drag_fired();
    const bool drag_changed = router_.drag().take_changed();
    if ((stats.consumed > 0 || drag_changed) && post_dispatch_ != nullptr) {
        post_dispatch_(post_dispatch_user_, router_, fired_accelerators());
    }
    if (stats.consumed > 0 || drag_changed || scrolling ||
        (gestures_enabled_ && router_.drag().awaiting_long_press())) {
        loop.request_frame();
    }
    return stats;
}

void InputPump::filter_files(FileList& files) const {
    if (file_filter_ == nullptr) {
        return;
    }
    const std::size_t offered = files.paths.size();
    std::erase_if(files.paths, [this](const std::string& path) { return !file_filter_(path); });
    files.rejected += static_cast<std::uint32_t>(offered - files.paths.size());
}

void InputPump::record_fired(BindingId id) {
    if (fired_count_ < fired_.size()) {
        fired_[fired_count_++] = id;
    } else {
        ++dropped_accelerators_;
    }
}

void InputPump::collect_drag_fired() {
    for (const BindingId id : router_.drag().fired()) {
        record_fired(id);
    }
    router_.drag().clear_fired();
}

void InputPump::apply_drag_long_press(Node& root) {
    for (const GestureEvent& gesture : gesture_arena_.events()) {
        if (gesture.kind == GestureKind::LongPress && gesture.phase == GesturePhase::Began) {
            (void)router_.drag_long_press(root, gesture.pointer_id);
        }
    }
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
    fired_count_ = 0;
    if (gesture_root_ != nullptr) {
        apply_drag_long_press(*gesture_root_);
    }
    deliver_gestures();
    // A lift by long press has no input batch of its own to report its callback with.
    collect_drag_fired();
    if (router_.drag().take_changed() && post_dispatch_ != nullptr) {
        post_dispatch_(post_dispatch_user_, router_, fired_accelerators());
    }
}

void InputPump::apply_context_menu_long_press(Node& root) {
    if (context_menu_hook_ == nullptr) {
        return;
    }
    if (router_.drag().dragging()) {
        return; // the long press lifted an item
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
                detail::effective_touch_action(*gesture_root_, event.target_id))) {
            continue;
        }
        // The scene LongPress dispatch runs before the callback so observers see the post-dispatch
        // scene (the same order as the scroll handoff in pump()).
        if (event.kind == GestureKind::LongPress && event.phase == GesturePhase::Began &&
            !router_.drag().dragging()) {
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

bool InputPump::chain_has_event_binding(const Node& target, EventType type) {
    for (const Node* node = &target; node != nullptr; node = node->parent()) {
        if (node->has_event_binding(type)) {
            return true;
        }
    }
    return false;
}

void InputPump::dispatch_gesture_scene(Node& root) {
    gesture_blocked_.fill(false);
    const std::span<const GestureEvent> events = gesture_arena_.events();
    for (std::size_t i = 0; i < events.size() && i < gesture_blocked_.size(); ++i) {
        const GestureEvent& gesture = events[i];
        EventType type = EventType::Tap;
        if (!gesture_event_type(gesture.kind, type)) {
            continue;
        }
        if ((gesture.kind == GestureKind::Pinch || gesture.kind == GestureKind::Rotate) &&
            !style::touch_action_allows_pinch(
                detail::effective_touch_action(root, gesture.target_id))) {
            continue;
        }
        Node* const target = find_node_by_id(root, static_cast<NodeId>(gesture.target_id));
        if (target == nullptr || !chain_has_event_binding(*target, type)) {
            continue;
        }
        Event scene;
        scene.type = type;
        scene.x = gesture.x;
        scene.y = gesture.y;
        scene.button = gesture.button;
        scene.pointer_id = gesture.pointer_id;
        scene.pointer_kind = gesture.pointer_kind;
        scene.modifiers = gesture.modifiers;
        scene.is_primary = gesture.is_primary;
        scene.timestamp_s = gesture.timestamp_s;
        // Borrowed for this synchronous dispatch (Event::gesture); the converter copies values.
        scene.gesture = &gesture;
        (void)dispatch_event_to(*target, scene);
        gesture_blocked_[i] = scene.prevent_default;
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
    clear_pinch_slots();
}

} // namespace tessera::ui
