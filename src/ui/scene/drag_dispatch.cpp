// SPDX-License-Identifier: MIT

// Which input events a drag session takes from the router (ADR-091, drag-and-drop-v1.md section 3).
// `InputRouter::dispatch` is the drag layer in front of `dispatch_content`: without a registered
// source it only forwards.

#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <utility>

namespace tessera::ui {
namespace {

bool is_key(const InputEvent& input) {
    return input.type == InputEventType::KeyDown || input.type == InputEventType::KeyUp;
}

bool is_text(const InputEvent& input) {
    return input.type == InputEventType::Text || input.type == InputEventType::EditText ||
           input.type == InputEventType::CompositionStart ||
           input.type == InputEventType::CompositionUpdate ||
           input.type == InputEventType::CompositionEnd;
}

bool is_space_or_enter(std::uint32_t code) {
    return code == key::kSpace || code == key::kEnter;
}

InputDispatchResult consumed(EventType type) {
    InputDispatchResult result;
    result.type = type;
    result.dispatched = true;
    return result;
}

} // namespace

InputDispatchResult InputRouter::dispatch(Node& root, const InputEvent& input) {
    root_ = &root;
    InputDispatchResult result;
    if (input.type == InputEventType::FileDragMove) {
        drag_.file_move(root, input.x, input.y);
        result.dispatched = drag_.over() != nullptr;
        return result;
    }
    if (input.type == InputEventType::FileDragLeave || input.type == InputEventType::FileDrop) {
        // A drop's files arrive through `dispatch_file_drop`; without them it only ends the drag.
        drag_.file_leave(root);
        return result;
    }
    if (input.type == InputEventType::PointerDown && drag_.files_over()) {
        drag_.file_leave(root); // a backend lost the leave of a file drag
    }
    if (drag_take(root, input, result)) {
        return result;
    }
    // A press on a source arms the session before the content sees it, so static text selection
    // does not start under a drag.
    if (input.type == InputEventType::PointerDown && capture_count_ == 0 &&
        (input.button == PointerButton::Left || input.button == PointerButton::None)) {
        if (Node* const hit = root.hit_test_deep(input.x, input.y)) {
            if (DragSource* const source = drag_.source_for_press(*hit)) {
                drag_.arm(*source, input);
            }
        }
    }
    result = dispatch_content(root, input);
    if (input.type == InputEventType::PointerDown && scrollbar_drag_.node_id != 0 &&
        scrollbar_drag_.pointer_id == input.pointer_id) {
        drag_.disarm(); // the press took the scrollbar thumb
    }
    if (input.type == InputEventType::Wheel) {
        drag_.refresh(root); // the content moved under the pointer
    }
    return result;
}

InputDispatchResult InputRouter::dispatch_file_drop(Node& root, const InputEvent& input,
                                                    FileList files) {
    root_ = &root;
    InputDispatchResult result;
    drag_.file_drop(root, input.x, input.y, std::move(files));
    result.dispatched = true;
    return result;
}

bool InputRouter::drag_take(Node& root, const InputEvent& input, InputDispatchResult& result) {
    if (input.type == InputEventType::KeyUp && input.key == key::kSpace && drag_swallow_space_up_) {
        // The release of the Space that lifted or dropped must not click the source.
        drag_swallow_space_up_ = false;
        result = consumed(EventType::KeyUp);
        return true;
    }
    if (input.type == InputEventType::Blur || input.type == InputEventType::Focus) {
        drag_.cancel(root);
        return false;
    }
    if (drag_.dragging()) {
        return drag_take_lifted(root, input, result);
    }
    if (drag_.phase() == DragSession::Phase::Armed) {
        if (input.type == InputEventType::PointerMove && drag_.armed_move(input)) {
            drag_lift(root);
            drag_.move(root, input.x, input.y);
            result = consumed(EventType::PointerMove);
            return true;
        }
        if ((input.type == InputEventType::PointerUp ||
             input.type == InputEventType::PointerCancel) &&
            input.pointer_id == drag_.pointer_id()) {
            drag_.disarm();
        }
        return false;
    }
    if (input.type != InputEventType::KeyDown || input.key != key::kSpace || input.repeat ||
        has_modifier(input.modifiers, Modifier::Control) ||
        has_modifier(input.modifiers, Modifier::Alt) ||
        has_modifier(input.modifiers, Modifier::Meta)) {
        return false;
    }
    focus_manager_.set_root(root);
    Node* const focused = focus_manager_.focused();
    DragSource* const source = focused != nullptr ? drag_.source_on(*focused) : nullptr;
    if (source == nullptr) {
        return false;
    }
    drag_.lift_keyboard(root, *source);
    drag_swallow_space_up_ = true;
    result = consumed(EventType::KeyDown);
    return true;
}

bool InputRouter::drag_take_lifted(Node& root, const InputEvent& input,
                                   InputDispatchResult& result) {
    if (is_key(input)) {
        const bool down = input.type == InputEventType::KeyDown;
        if (down && input.key == key::kEscape) {
            drag_.cancel(root);
        } else if (down && drag_.keyboard()) {
            if (input.key == key::kArrowDown || input.key == key::kArrowRight) {
                drag_.cycle(root, 1);
            } else if (input.key == key::kArrowUp || input.key == key::kArrowLeft) {
                drag_.cycle(root, -1);
            } else if (is_space_or_enter(input.key) && !input.repeat) {
                drag_swallow_space_up_ = input.key == key::kSpace;
                drag_.drop(root);
            }
        }
        result = consumed(down ? EventType::KeyDown : EventType::KeyUp);
        return true;
    }
    if (is_text(input)) {
        result = consumed(EventType::Text);
        return true;
    }
    if (drag_.keyboard()) {
        if (input.type == InputEventType::PointerDown) {
            drag_.cancel(root); // the pointer takes over
        }
        return false;
    }
    const bool own = input.pointer_id == drag_.pointer_id();
    switch (input.type) {
    case InputEventType::PointerDown:
        result = consumed(EventType::PointerDown); // one drag at a time
        return true;
    case InputEventType::PointerMove:
        if (!own) {
            return false;
        }
        drag_.move(root, input.x, input.y);
        result = consumed(EventType::PointerMove);
        return true;
    case InputEventType::PointerUp:
        if (!own) {
            return false;
        }
        drag_.move(root, input.x, input.y);
        drag_.drop(root);
        result = consumed(EventType::PointerUp);
        return true;
    case InputEventType::PointerCancel:
        if (!own) {
            return false;
        }
        drag_.cancel(root);
        result = consumed(EventType::PointerCancel);
        return true;
    default:
        return false;
    }
}

void InputRouter::drag_lift(Node& root) {
    // The content's press ends here, as a browser fires `pointercancel` when a drag starts: no
    // click, no `:active`, no selection.
    InputEvent cancel = drag_.press_event();
    cancel.type = InputEventType::PointerCancel;
    (void)dispatch_content(root, cancel);
    drag_.lift_pointer(root);
}

bool InputRouter::drag_long_press(Node& root, std::uint32_t pointer_id) {
    if (!drag_.awaiting_long_press() || drag_.pointer_id() != pointer_id) {
        return false;
    }
    drag_lift(root);
    return drag_.dragging();
}

} // namespace tessera::ui
