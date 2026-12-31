// SPDX-License-Identifier: MIT
//
// The back and forward default actions of the input router (navigation-v1.md section 10.1).

#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

namespace tessera::ui {

bool InputRouter::history_key(const InputEvent& input) {
    if (history_default_ == nullptr || input.repeat) {
        return false;
    }
    if (input.key == key::kBrowserBack || input.key == key::kBrowserForward) {
        return history_default_(history_default_user_, input.key == key::kBrowserForward);
    }
    // Alt alone: AltGr is Control+Alt, and the other chords belong to the app and the platform.
    const bool alt_alone = has_modifier(input.modifiers, Modifier::Alt) &&
                           !has_modifier(input.modifiers, Modifier::Control) &&
                           !has_modifier(input.modifiers, Modifier::Shift) &&
                           !has_modifier(input.modifiers, Modifier::Meta);
    if (!alt_alone || (input.key != key::kArrowLeft && input.key != key::kArrowRight)) {
        return false;
    }
    return history_default_(history_default_user_, input.key == key::kArrowRight);
}

void InputRouter::history_button(const InputEvent& input, bool prevented) {
    if (input.type == InputEventType::PointerDown) {
        history_prevented_ = prevented;
        return;
    }
    if (input.type != InputEventType::PointerUp) {
        return;
    }
    if (!history_prevented_ && !prevented && history_default_ != nullptr) {
        (void)history_default_(history_default_user_, input.button == PointerButton::Forward);
    }
    history_prevented_ = false;
}

} // namespace tessera::ui
