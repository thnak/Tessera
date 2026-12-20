// SPDX-License-Identifier: MIT
//
// App-side input-method text context (issue #1130, split from #1095): the focused text field's
// surrounding text, byte cursor/anchor and purpose go to `hal::Window::set_text_input_surrounding`
// and `set_text_input_purpose` (changes only), and the platform's `DeleteSurrounding` input event
// is applied to that field as one committed edit. Not a public header.
//
// A Password field publishes an empty surrounding text: the secret must not reach the input method.

#pragma once

#include "tessera/hal/text_input.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <optional>
#include <string>

namespace tessera::app::detail {

// What the last publish sent, so an unchanged field makes no platform call.
struct TextInputSurroundingState {
    const ui::Node* node = nullptr;
    std::optional<hal::TextInputSurrounding> sent;
    std::optional<hal::TextInputPurpose> sent_purpose;
};

// Publishes the focused field's surrounding text and purpose when they changed since `state`. A
// null or non-field `focused` publishes nothing and forgets the field, so one that regains focus
// republishes; the window is told the field lost focus (`set_text_input_active(false)`) once.
// Returns true when a text-context call was made. Never blocks and never throws.
bool sync_text_input_surrounding(hal::Window& window, const ui::Node* focused,
                                 TextInputSurroundingState& state);

// Applies a `DeleteSurrounding` event (selection_start bytes before the caret, selection_end after)
// to `focused`'s text runtime. True when the event was consumed (the field exists and deleted
// something); a stale count clamps to the buffer.
bool apply_delete_surrounding(ui::Node* focused, const ui::InputEvent& event);

} // namespace tessera::app::detail
