// SPDX-License-Identifier: MIT

#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/key_scroll.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "text_input_dispatch.hpp"
#include "volume_dispatch.hpp"
#include "wheel_dispatch.hpp"

namespace tessera::ui {
namespace {

bool key_event_type(InputEventType input, EventType& output) {
    switch (input) {
    case InputEventType::KeyDown:
        output = EventType::KeyDown;
        return true;
    case InputEventType::KeyUp:
        output = EventType::KeyUp;
        return true;
    default:
        return false;
    }
}
bool pointer_event_type(InputEventType input, EventType& output) {
    switch (input) {
    case InputEventType::PointerDown:
        output = EventType::PointerDown;
        return true;
    case InputEventType::PointerUp:
        output = EventType::PointerUp;
        return true;
    case InputEventType::PointerMove:
        output = EventType::PointerMove;
        return true;
    case InputEventType::PointerCancel:
        output = EventType::PointerCancel;
        return true;
    default:
        return false;
    }
}
void fill_pointer_fields(Event& event, const InputEvent& input) {
    event.x = input.x;
    event.y = input.y;
    event.button = input.button;
    event.pointer_id = input.pointer_id;
    event.pointer_kind = input.pointer_kind;
    event.pressure = input.pressure;
    event.timestamp_s = input.timestamp_s;
    event.is_primary = input.is_primary;
    event.modifiers = input.modifiers;
}
Event make_pointer_event(EventType type, const InputEvent& input) {
    Event event;
    event.type = type;
    fill_pointer_fields(event, input);
    return event;
}

// True for the two keyboard context-menu chords (issue #1327): Shift+F10 and the dedicated Menu
// key. Both are KeyDown only; a repeat KeyDown asks again, like a repeated F10 in a browser.
bool is_context_menu_key(const InputEvent& input) {
    if (input.type != InputEventType::KeyDown) {
        return false;
    }
    if (input.key == key::kMenu) {
        return true;
    }
    return input.key == key::kF1 + 9 && has_modifier(input.modifiers, Modifier::Shift);
}

// Dispatches one ContextMenu request to `target` (issue #1327): bubbles through bindings like a
// click, and reports through `result` whether the default survives. The scene position the event
// carries is the pointer for a secondary press and the node's world-bounds centre for a keyboard
// request (no pointer to name); generated bindings then see it mapped into each bound node's box
// space, like every other pointer event. The same scene point is reported on the result so the
// app host anchors the default menu at the press point instead of a bound corner.
void dispatch_context_menu(Node& target, const InputEvent& input, bool keyboard,
                           InputDispatchResult& result) {
    Event event;
    event.type = EventType::ContextMenu;
    event.keyboard_triggered = keyboard;
    event.button = keyboard ? PointerButton::None : PointerButton::Right;
    event.pointer_id = input.pointer_id;
    event.pointer_kind = input.pointer_kind;
    event.timestamp_s = input.timestamp_s;
    event.modifiers = input.modifiers;
    if (keyboard) {
        const rhi::Rect bounds = target.world_bounds();
        event.x = bounds.x + bounds.width * 0.5f;
        event.y = bounds.y + bounds.height * 0.5f;
    } else {
        event.x = input.x;
        event.y = input.y;
    }
    // The scene point a handler anchors a menu at (`<Overlay anchorPoint>`), preserved across the
    // node-space mapping generated bindings receive (issue #1327).
    event.scene_x = event.x;
    event.scene_y = event.y;
    (void)dispatch_event_to(target, event);
    result.type = EventType::ContextMenu;
    result.target = &target;
    result.target_id = target.id();
    result.dispatched = true;
    result.context_menu_requested = !event.prevent_default && !event.handled;
    result.context_menu_keyboard = keyboard;
    result.context_menu_x = event.x;
    result.context_menu_y = event.y;
    if (result.context_menu_requested) {
        result.context_menu_target = &target;
    }
}
Event make_key_event(EventType type, const InputEvent& input) {
    Event event;
    event.type = type;
    fill_pointer_fields(event, input);
    event.key = input.key;
    event.text_codepoint = input.text_codepoint;
    event.repeat = input.repeat;
    return event;
}
InputDispatchResult dispatch_to_target(Node& target, Event& event) {
    InputDispatchResult result;
    result.type = event.type;
    result.target = &target;
    result.target_id = target.id();
    result.dispatched = dispatch_event_to(target, event);
    return result;
}

} // namespace

InputDispatchResult dispatch_input(Node& root, const InputEvent& input) {
    InputDispatchResult result;
    EventType type = EventType::PointerMove;
    // The capture-free function has no router state to resolve a capture against, so a
    // PointerCancel input stays undispatched here (issue #1704); the router path dispatches it.
    if (input.type == InputEventType::PointerCancel) {
        return result;
    }
    if (!pointer_event_type(input.type, type)) {
        return result;
    }
    result.type = type;

    Node* target = root.hit_test_deep(input.x, input.y);
    if (target == nullptr) {
        return result;
    }
    Event event = make_pointer_event(type, input);
    return dispatch_to_target(*target, event);
}

InputDispatchResult InputRouter::dispatch_content(Node& root, const InputEvent& input) {
    // Captures resolve through the root of the scene currently receiving input.
    root_ = &root;

    InputDispatchResult result;
    if (input.type == InputEventType::PointerDown || input.type == InputEventType::Wheel ||
        input.type == InputEventType::Blur || input.type == InputEventType::Focus) {
        menubar_ = {}; // the pointer or the window took over: no Alt tap, nowhere to return to
    }
    if (input.type == InputEventType::PointerCancel) {
        // A real PointerCancel input dispatches a scene PointerCancel to the pointer's capture
        // target BEFORE any cleanup (issue #1704): the handler must still see the capture, hover
        // and active state as a PointerUp handler does, plus node-space coords through bindings.
        // No capture target (uncaptured or pruned under this root) dispatches nothing - a cancel
        // for a pointer that is not live is silent. A window Focus/Blur below never synthesizes
        // per-pointer PointerCancel events (documented clear-all).
        InputDispatchResult cancel_result;
        if (Node* target = take_capture_target(input.pointer_id)) {
            Event event = make_pointer_event(EventType::PointerCancel, input);
            cancel_result = dispatch_to_target(*target, event);
        }
        // A cancelled sequence ends that pointer. A cancelled mouse/pen primary also leaves the
        // hover chain (out/leave fire); touch never owns hover, so a touch cancel leaves it alone.
        if (input.pointer_id == primary_pointer_id_) {
            clear_active();
            if (input.pointer_kind != PointerKind::Touch) {
                clear_hover(true, input);
                pointer_sample_.valid = false;
            }
        }
        static_selection_release(root, input);
        clicks_.cancel(input.pointer_id);
        remove_capture(input.pointer_id);
        promote_primary_after(input.pointer_id);
        return cancel_result;
    }
    if (input.type == InputEventType::Blur || input.type == InputEventType::Focus) {
        // Window focus changes cancel every in-flight press and drop the hover chain (out/leave
        // fire) plus active: no pointer can be considered over the scene any more. Scene
        // Focus/Blur are owned by FocusManager and are not synthesized here.
        InputEvent release = input;
        release.pointer_id = static_selection_pointer_;
        static_selection_release(root, release); // a no-op unless a gesture is in flight
        clear_captures();
        clicks_.clear();
        clear_hover(true, input);
        clear_active();
        primary_pointer_id_ = 0;
        pointer_sample_.valid = false;
        text_prevented_ = false;
        return result;
    }

    // Key, text, and sequential focus all need the root to resolve the focused node.
    focus_manager_.note_input(input); // the focus-visible modality, before any handler runs
    focus_manager_.set_root(root);
    focus_manager_.sync_focus_trap(root); // `focusTrap` scopes (issue #236)

    EventType type = EventType::PointerMove;
    if (key_event_type(input.type, type)) {
        result.type = type;
        bool prevent_default = false;
        bool consumed = false;
        if (Node* target = focus_manager_.focused()) {
            Event event = make_key_event(type, input);
            result = dispatch_to_target(*target, event);
            prevent_default = event.prevent_default;
            consumed = event.handled || event.prevent_default;
        }
        text_prevented_ = type == EventType::KeyDown && prevent_default;
        if (type == EventType::KeyDown && !consumed && input.key == key::kEscape &&
            escape_default_ != nullptr) {
            consumed = escape_default_(escape_default_user_);
        }
        consumed = menubar_key(root, input, consumed, result);
        // Issue #1327: Shift+F10 / Menu key asks for the context menu at the focused node. It
        // runs after the node's own key handler (which may consume the key) and only when the
        // handler did not; a handler that wants the menu asks through `onContextMenu` instead.
        if (type == EventType::KeyDown && !consumed && is_context_menu_key(input)) {
            if (Node* target = focus_manager_.focused()) {
                dispatch_context_menu(*target, input, true, result);
                if (result.context_menu_requested) {
                    return result;
                }
            }
        }
        synthesize_key_click(input, consumed);

        // Accelerators run after the focused node's handler and only when the key event was not
        // consumed by it (a text field opts out by setting handled or prevent_default). A fired
        // accelerator also suppresses the router's Tab focus default action below. KeyUp never
        // fires bindings.
        if (type == EventType::KeyDown && !consumed) {
            const BindingId fired = accelerators_.dispatch(input);
            if (fired != kInvalidBindingId) {
                result.accelerator_fired = fired;
            }
        }

        // Default actions, only for a KeyDown nobody consumed: browser-style back and forward
        // (Alt+Left/Right, the browser keys), then the static copy and select-all chords (issue
        // #1326 slices 2 and 3b). A focused editable's own Ctrl+C/Ctrl+A/Alt+arrow and an app
        // accelerator on the same chord win; each of these consumes the key.
        if (type == EventType::KeyDown && !consumed && !prevent_default &&
            result.accelerator_fired == kInvalidBindingId) {
            consumed = history_key(input) || static_selection_copy(root, input) ||
                       static_selection_select_all(root, input);
        }

        // Default action: Tab moves sequential focus unless a handler prevented it, even with no
        // focused node (FocusManager starts at the first or last candidate, though a key event
        // itself needs a target). FocusManager enforces the modal trap.
        if (type == EventType::KeyDown && input.key == key::kTab) {
            if (prevent_default) {
                result.default_prevented = true;
            } else if (result.accelerator_fired == kInvalidBindingId) {
                Node* const before = focus_manager_.focused();
                const bool cycled = has_modifier(input.modifiers, Modifier::Shift)
                                        ? focus_manager_.focus_previous(root)
                                        : focus_manager_.focus_next(root);
                // A single focus candidate wraps to itself; report only an actual change.
                result.focus_moved = cycled && focus_manager_.focused() != before;
                if (cycled) {
                    // Keyboard modality: sequential traversal shows the focus ring, including when
                    // a Blur handler redirected focus to another node.
                    focus_manager_.set_focus_visible(true);
                }
            }
        }
        // Default action: an arrow key (or Home/End) inside a `focusGroup` moves focus among its
        // items unless a handler consumed it (issue #236).
        if (type == EventType::KeyDown && !consumed && !prevent_default) {
            if (focus_manager_.move_in_focus_group(
                    root, input.key, has_modifier(input.modifiers, Modifier::Control))) {
                result.focus_moved = true;
                focus_manager_.set_focus_visible(true);
                // Selection follows focus in a radio group (issue #1035) and in a tab list (the
                // WAI-ARIA automatic activation, issue #240): an arrow key that lands on a radio
                // or a tab selects it, as the web does. Home/End only move.
                Node* const landed = focus_manager_.focused();
                if (landed != nullptr &&
                    (landed->role_kind() == AriaRole::Radio ||
                     landed->role_kind() == AriaRole::Tab) &&
                    input.key != key::kHome && input.key != key::kEnd) {
                    (void)dispatch_click(*landed, ClickSource::Keyboard, &input);
                }
            }
        }
        // Default action: an unconsumed navigation key scrolls the focused node's container, else
        // the one under the pointer (interaction-defaults-v1 section 7.2). A focus-group move, a
        // fired accelerator or a handler that consumed the key all keep it for themselves.
        if (type == EventType::KeyDown && !consumed && !prevent_default && !result.focus_moved &&
            result.accelerator_fired == kInvalidBindingId &&
            is_scroll_key(input.key, input.modifiers)) {
            Node* start = focus_manager_.focused();
            if (start == nullptr) {
                start = hovered();
            }
            if (start != nullptr) {
                (void)apply_key_scroll(*start, input.key, wheel_smoothing_);
            }
        }
        return result;
    }

    if (input.type == InputEventType::VolumeKey) {
        return dispatch_volume_key(focus_manager_.focused(), input);
    }

    if (input.type == InputEventType::Text) {
        if (text_prevented_) {
            result.type = EventType::Text;
            result.default_prevented = true;
            return result;
        }
        return dispatch_text(focus_manager_, root, input);
    }

    if (input.type == InputEventType::CompositionStart ||
        input.type == InputEventType::CompositionUpdate ||
        input.type == InputEventType::CompositionEnd || input.type == InputEventType::EditText) {
        // IME plumbing: composition and committed edit text go to the focused node through the
        // normal dispatch path. Without focus the event is dropped. `prevent_default` is advisory
        // for these types (there is no framework text insertion yet).
        EventType composition_type = EventType::CompositionStart;
        if (!composition_event_type(input.type, composition_type)) {
            return result;
        }
        result.type = composition_type;
        Node* target = focus_manager_.focused();
        if (target == nullptr) {
            return result;
        }
        Event event = make_composition_event(composition_type, input);
        return dispatch_to_target(*target, event);
    }

    if (input.type == InputEventType::Wheel) {
        return dispatch_wheel(root, input, wheel_smoothing_, &scroll_physics_);
    }

    if (!pointer_event_type(input.type, type)) {
        return result;
    }
    result.type = type;
    // The back and forward mouse buttons reach handlers but move no focus, hover or click.
    if (is_history_button(input.button)) {
        Event event = make_pointer_event(type, input);
        if (Node* target = root.hit_test_deep(input.x, input.y)) {
            result = dispatch_to_target(*target, event);
        }
        history_button(input, event.prevent_default);
        return result;
    }
    if (dispatch_scrollbar_pointer(root, input)) {
        return result;
    }

    if (input.type == InputEventType::PointerDown) {
        // The first press while no pointer is captured becomes the primary pointer; it drives the
        // hover/active pseudo-states for the whole press.
        if (capture_count_ == 0) {
            primary_pointer_id_ = input.pointer_id;
        }
        const bool primary = input.pointer_id == primary_pointer_id_;
        if (primary) {
            note_pointer_sample(input);
        }
        Node* target = root.hit_test_deep(input.x, input.y);
        if (target == nullptr) {
            release_pointer_capture(input.pointer_id);
            // A press that lands outside the scene cannot stay active on an older target.
            if (primary) {
                clear_active();
            }
            // A click outside the scene must not break an active modal trap.
            if (focus_manager_.modal_root() == nullptr) {
                focus_manager_.clear_focus();
            }
            return result;
        }
        stop_fling_chain(*target); // a press catches a fling where it is
        if (primary) {
            set_active(target);
        }
        // Bounded implicit capture; a press beyond the bound still dispatches uncaptured.
        set_pointer_capture(target, input.pointer_id);
        clicks_.press(*target, input, primary);
        // Static selection starts on the press itself (issue #1326 slice 2): the bridge peeks
        // nothing - the streak was peeked from the synthesizer above, which still owns the
        // release-time count. A press outside a candidate still clears any settled selection
        // through the bridge, so the previous node's decoration never outlives its replacement.
        static_selection_press(root, *target, input, primary);
        // As in a browser, a press focuses the nearest focusable node around it: a press on the
        // text of a button focuses the button.
        Node* focus_target = target;
        while (focus_target != nullptr && !focus_target->focusable()) {
            focus_target = focus_target->parent();
        }
        if (focus_target != nullptr) {
            // request_focus rejects targets outside the active modal subtree.
            if (focus_manager_.request_focus(focus_target, false)) {
                // Pointer modality never shows the keyboard focus ring, including when a Blur
                // handler moved focus somewhere else during the request.
                focus_manager_.set_focus_visible(false);
            }
        } else if (focus_manager_.allows_focus(*target)) {
            focus_manager_.clear_focus();
        }
        // Issue #1327: a secondary-button press asks for the context menu at the press point
        // before the press itself is delivered, so a handler's `preventDefault` (or an app menu
        // with `handled`) replaces the default text menu. The press still dispatches normally:
        // right-button PointerDown handlers are not suppressed, matching the web.
        if (input.button == PointerButton::Right) {
            dispatch_context_menu(*target, input, false, result);
            result.type = type;
        }
        Event event = make_pointer_event(type, input);
        InputDispatchResult pressed = dispatch_to_target(*target, event);
        pressed.context_menu_requested = result.context_menu_requested;
        pressed.context_menu_target = result.context_menu_target;
        pressed.context_menu_keyboard = result.context_menu_keyboard;
        pressed.context_menu_x = result.context_menu_x;
        pressed.context_menu_y = result.context_menu_y;
        return pressed;
    }

    if (input.type == InputEventType::PointerMove) {
        clicks_.move(input);
        static_selection_drag(root, input);
        const bool primary = input.pointer_id == primary_pointer_id_;
        // Touch contacts never hover (there is no pre-contact position); mouse and pen do when
        // they are the primary pointer. A captured pointer freezes hover: moves are dispatched to
        // the capture target but do not change the hover chain or fire enter/leave.
        const bool hovers = input.pointer_kind != PointerKind::Touch;
        if (primary && hovers) {
            note_pointer_sample(input);
        }
        Node* capture_target = take_capture_target(input.pointer_id);
        Node* hit = nullptr;
        if (primary || capture_target == nullptr) {
            hit = root.hit_test_deep(input.x, input.y);
        }
        if (primary && hovers && capture_target == nullptr) {
            set_hover(hit, input);
        }
        Node* target = capture_target != nullptr ? capture_target : hit;
        if (target == nullptr) {
            return result;
        }
        Event event = make_pointer_event(type, input);
        return dispatch_to_target(*target, event);
    }

    // PointerUp: deliver to that pointer's capture target, else the node under the cursor, then
    // end the press. The active bit is cleared before dispatch so `:active` never outlives the
    // button; the capture is released after dispatch, as before.
    const bool primary = input.pointer_id == primary_pointer_id_;
    if (primary) {
        note_pointer_sample(input);
    }
    Node* target = take_capture_target(input.pointer_id);
    if (target == nullptr) {
        target = root.hit_test_deep(input.x, input.y);
    }
    if (primary) {
        clear_active();
    }
    InputDispatchResult dispatched;
    if (target != nullptr) {
        Event event = make_pointer_event(type, input);
        dispatched = dispatch_to_target(*target, event);
    }
    // The gesture ends here; the range stays (issue #1326 slice 2). Released after the PointerUp
    // dispatch so a handler that reads the selection during the up event still sees the gesture.
    static_selection_release(root, input);
    synthesize_pointer_click(root, input);
    remove_capture(input.pointer_id);
    promote_primary_after(input.pointer_id);
    return dispatched;
}

} // namespace tessera::ui
