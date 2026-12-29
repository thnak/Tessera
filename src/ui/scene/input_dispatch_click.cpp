// SPDX-License-Identifier: MIT

// Click synthesis wiring of the InputRouter (issue #6); the rules live in ClickSynthesizer.

#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

namespace tessera::ui {
namespace {

void fill_pointer(Event& event, const InputEvent& input) {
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

std::string_view aria_value(const Node& node, std::string_view name) {
    for (const AriaAttribute& pair : node.aria_attributes()) {
        if (pair.name == name) {
            return pair.value;
        }
    }
    return {};
}

// First node under `node`, in tree order, whose `id` is `id`.
Node* find_by_element_id(Node& node, std::string_view id) {
    if (node.element_id() == id) {
        return &node;
    }
    for (const auto& child : node.live_children()) {
        if (Node* found = find_by_element_id(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

// What a label's click activates once the control has focus: the controls whose own click is their
// meaning. A text field just takes focus, as in a browser.
bool activates_on_click(const Node& control) {
    const AriaRole role = control.role_kind();
    return control.element_kind() == ElementKind::Button || role == AriaRole::Button ||
           role == AriaRole::Checkbox || role == AriaRole::Radio || role == AriaRole::Switch ||
           role == AriaRole::Link;
}

} // namespace

bool InputRouter::dispatch_click(Node& target, ClickSource source, const InputEvent* input) {
    Event event;
    event.type = EventType::Click;
    event.click_source = source;
    if (input != nullptr) {
        fill_pointer(event, *input);
    }
    if (source != ClickSource::Pointer) {
        // Keyboard and accessibility activations have no pointer: click at the node center with the
        // primary button, as the ClickEvent schema documents.
        const rhi::Rect bounds = target.world_bounds();
        event.x = bounds.x + bounds.width * 0.5f;
        event.y = bounds.y + bounds.height * 0.5f;
        event.button = PointerButton::Left;
        event.is_primary = true;
        if (input == nullptr) {
            event.modifiers = Modifier::None;
        }
    }
    const bool dispatched = dispatch_event_to(target, event);
    if (dispatched && !event.stopped && !in_default_action_) {
        run_click_default_action(target);
    }
    return dispatched;
}

// The second click of a double click (issue #1328): same pointer fields as the click, no default
// action. Dispatched after the click, so a handler that removes the target ends it.
bool InputRouter::dispatch_double_click(Node& target, const InputEvent& input) {
    Event event;
    event.type = EventType::DoubleClick;
    fill_pointer(event, input);
    return dispatch_event_to(target, event);
}

void InputRouter::run_click_default_action(Node& target) {
    // The nearest link or label around the click: a click on a span's parent, or on an icon inside
    // the link, still follows it.
    for (Node* node = &target; node != nullptr; node = node->parent()) {
        if (node->role_kind() == AriaRole::Link) {
            const std::string_view href = aria_value(*node, "aria-href");
            if (!href.empty()) {
                if (link_handler_) {
                    in_default_action_ = true;
                    link_handler_(*node, href);
                    in_default_action_ = false;
                }
                return;
            }
        }
        const std::string_view control_id = aria_value(*node, "aria-for");
        if (control_id.empty() || root_ == nullptr) {
            continue;
        }
        Node* const control = find_by_element_id(*root_, control_id);
        if (control == nullptr || control == node) {
            return;
        }
        in_default_action_ = true;
        (void)focus_manager_.request_focus(control);
        if (activates_on_click(*control)) {
            (void)dispatch_click(*control, ClickSource::Accessibility, nullptr);
        }
        in_default_action_ = false;
        return;
    }
}

void InputRouter::synthesize_pointer_click(Node& root, const InputEvent& input) {
    ClickSynthesizer::Press press;
    if (!clicks_.take(input.pointer_id, press) || press.exceeded_slop ||
        !ClickSynthesizer::button_can_click(input.button)) {
        return;
    }
    // The pressed node may have left the scene during the press; a stale entry never clicks.
    Node* const pressed = resolve(CaptureEntry{press.pointer_id, press.node_id, press.node});
    if (pressed == nullptr) {
        return;
    }
    Node* const released = root.hit_test_deep(input.x, input.y);
    if (Node* const target = ClickSynthesizer::common_ancestor(pressed, released)) {
        const NodeId target_id = target->id();
        // Only a primary press is ever recorded, so every click that gets here may pair up. The
        // streak extends past 2 (issue #1326) but the DoubleClick event is still exactly the
        // streak-2 click: a third click in the window does not re-fire it.
        const std::uint32_t streak =
            clicks_.register_click(target_id, input.x, input.y, input.timestamp_s);
        (void)dispatch_click(*target, ClickSource::Pointer, &input);
        if (streak == 2U && resolve(CaptureEntry{input.pointer_id, target_id, target}) != nullptr) {
            (void)dispatch_double_click(*target, input);
        }
    }
}

void InputRouter::synthesize_key_click(const InputEvent& input, bool consumed) {
    Node* const focused = focus_manager_.focused();
    if (clicks_.key(input.type, input.key, input.repeat, input.modifiers, focused, consumed)) {
        (void)dispatch_click(*focused, ClickSource::Keyboard, &input);
    }
}

Node* InputRouter::key_active() const {
    Node* const focused = focus_manager_.focused();
    return focused != nullptr && focused->id() == clicks_.key_held_id() ? focused : nullptr;
}

bool InputRouter::invoke(Node& root, Node& target) {
    root_ = &root;
    return dispatch_click(target, ClickSource::Accessibility, nullptr);
}

void InputRouter::reset() {
    // The settled selection re-reads against the last scene before the router forgets it: a node
    // removed since the release loses its decoration here instead of painting a stale range.
    if (root_ != nullptr) {
        static_selection_revalidate(*root_);
    }
    end_static_selection_gesture();
    drag_.reset(root_);
    drag_swallow_space_up_ = false;
    clear_captures();
    clicks_.clear();
    // Reset drops state without synthesizing boundary events; there is no input being dispatched.
    clear_hover(false, InputEvent{});
    clear_active();
    primary_pointer_id_ = 0;
    pointer_sample_ = PointerSample{};
    text_prevented_ = false;
    root_ = nullptr;
    focus_manager_.reset();
}

} // namespace tessera::ui
