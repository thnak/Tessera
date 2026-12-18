// SPDX-License-Identifier: MIT

#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/click_synthesis.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <string_view>

namespace tessera::ui {
namespace {

float slop_for(PointerKind kind) {
    switch (kind) {
    case PointerKind::Touch:
        return ClickSynthesizer::kTouchSlop;
    case PointerKind::Pen:
        return ClickSynthesizer::kPenSlop;
    case PointerKind::Mouse:
    default:
        return -1.0f; // no slop
    }
}

std::size_t depth_of(const Node* node) {
    std::size_t depth = 0;
    for (; node != nullptr; node = node->parent()) {
        ++depth;
    }
    return depth;
}

} // namespace

void ClickSynthesizer::press(Node& target, const InputEvent& input, bool primary) {
    cancel(input.pointer_id); // a repeated press for one pointer restarts its sequence
    if (!primary || !button_can_click(input.button) || press_count_ == kMaxPresses) {
        return;
    }
    presses_[press_count_++] =
        Press{input.pointer_id, target.id(), &target, input.x, input.y, input.pointer_kind, false};
}

void ClickSynthesizer::move(const InputEvent& input) {
    for (std::size_t i = 0; i < press_count_; ++i) {
        Press& press = presses_[i];
        if (press.pointer_id != input.pointer_id) {
            continue;
        }
        const float slop = slop_for(press.kind);
        if (slop >= 0.0f && std::hypot(input.x - press.x, input.y - press.y) > slop) {
            press.exceeded_slop = true;
        }
        return;
    }
}

bool ClickSynthesizer::take(std::uint32_t pointer_id, Press& out) {
    for (std::size_t i = 0; i < press_count_; ++i) {
        if (presses_[i].pointer_id != pointer_id) {
            continue;
        }
        out = presses_[i];
        presses_[i] = presses_[--press_count_];
        presses_[press_count_] = Press{};
        return true;
    }
    return false;
}

void ClickSynthesizer::cancel(std::uint32_t pointer_id) {
    Press discarded;
    (void)take(pointer_id, discarded);
}

std::uint32_t ClickSynthesizer::register_click(NodeId target, float x, float y, double t) {
    // One more than the previous streak when this click continues it (same node, inside the
    // double-click window measured from that click), else a fresh streak. The 2 case is the
    // `DoubleClick` event; 3 and up continue the streak (triple-click word/paragraph selection,
    // issue #1326) without re-firing it.
    const std::uint32_t streak = streak_at_press(target, x, y, t);
    last_click_id_ = target;
    last_click_x_ = x;
    last_click_y_ = y;
    last_click_t_ = t;
    last_click_streak_ = streak;
    return streak;
}

std::uint32_t ClickSynthesizer::streak_at_press(NodeId target, float x, float y, double t) const {
    const bool continues = last_click_id_ != 0 && last_click_id_ == target &&
                           t - last_click_t_ >= 0.0 && t - last_click_t_ <= kDoubleClickSeconds &&
                           std::hypot(x - last_click_x_, y - last_click_y_) <= kDoubleClickSlop;
    return continues ? last_click_streak_ + 1U : 1U;
}

void ClickSynthesizer::clear() {
    last_click_id_ = 0;
    last_click_streak_ = 0;
    presses_ = {};
    press_count_ = 0;
    space_armed_id_ = 0;
    key_held_id_ = 0;
}

Node* ClickSynthesizer::common_ancestor(Node* a, Node* b) {
    if (a == nullptr || b == nullptr) {
        return nullptr;
    }
    std::size_t depth_a = depth_of(a);
    std::size_t depth_b = depth_of(b);
    while (depth_a > depth_b) {
        a = a->parent();
        --depth_a;
    }
    while (depth_b > depth_a) {
        b = b->parent();
        --depth_b;
    }
    while (a != b) {
        a = a->parent();
        b = b->parent();
        if (a == nullptr || b == nullptr) {
            return nullptr;
        }
    }
    return a;
}

bool ClickSynthesizer::keyboard_activatable(const Node& node) {
    const AriaRole role = node.role_kind();
    return node.element_kind() == ElementKind::Button || role == AriaRole::Button ||
           role == AriaRole::Switch || role == AriaRole::Checkbox || role == AriaRole::Radio ||
           role == AriaRole::Link || role == AriaRole::Tab || role == AriaRole::MenuItem ||
           role == AriaRole::Option;
}

// A checkbox and a radio take Space only, as on the web; a button and a switch also take Enter, a
// link takes Enter only; a tab takes both (manual activation, issue #240). A menu item and a
// listbox option take both (WAI-ARIA menu and listbox patterns), so a Menu or Select item needs no
// key handler of its own, and the click bubbles to the popup that closes on it.
bool ClickSynthesizer::enter_activates(const Node& node) {
    const AriaRole role = node.role_kind();
    return node.element_kind() == ElementKind::Button || role == AriaRole::Button ||
           role == AriaRole::Switch || role == AriaRole::Link || role == AriaRole::Tab ||
           role == AriaRole::MenuItem || role == AriaRole::Option;
}

bool ClickSynthesizer::key(InputEventType type, KeyCode key_code, bool repeat, Modifier modifiers,
                           const Node* focused, bool consumed) {
    const bool shortcut = has_modifier(modifiers, Modifier::Control) ||
                          has_modifier(modifiers, Modifier::Alt) ||
                          has_modifier(modifiers, Modifier::Meta);
    const bool eligible =
        focused != nullptr && !consumed && !shortcut && keyboard_activatable(*focused);
    if (type == InputEventType::KeyDown) {
        if (!eligible) {
            space_armed_id_ = 0;
            key_held_id_ = 0;
            return false;
        }
        if (key_code == key::kEnter) {
            if (enter_activates(*focused)) {
                key_held_id_ = focused->id();
            }
            return !repeat && enter_activates(*focused);
        }
        // Enter follows a link, Space does not (as in a browser); a button takes both.
        if (key_code == key::kSpace && focused->role_kind() != AriaRole::Link) {
            space_armed_id_ = focused->id();
            key_held_id_ = focused->id();
        }
        return false;
    }
    if (type == InputEventType::KeyUp && (key_code == key::kEnter || key_code == key::kSpace)) {
        key_held_id_ = 0;
    }
    if (type == InputEventType::KeyUp && key_code == key::kSpace) {
        const bool fire = eligible && space_armed_id_ != 0 && space_armed_id_ == focused->id();
        space_armed_id_ = 0;
        return fire;
    }
    return false;
}

} // namespace tessera::ui
