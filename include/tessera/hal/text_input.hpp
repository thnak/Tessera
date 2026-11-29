// SPDX-License-Identifier: MIT
//
// Text-input seam types of the window HAL: what the platform's input method needs to know about
// the focused field (issues #55, #1053, #1095). OS-free, like the rest of tessera/hal.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace tessera::hal {

// Caret rectangle of the focused text input, in logical window pixels (top-left origin).
struct TextInputRect {
    float x = 0.0F;
    float y = 0.0F;
    float width = 0.0F;
    float height = 0.0F;
};

// What kind of value the focused field holds, so the input method can pick a keyboard layout and
// turn prediction and learning off for secrets.
enum class TextInputPurpose : std::uint8_t { Normal, Password, Number, Email, Url, Phone };

// The most surrounding text one publish carries. Wayland's text-input-v3 caps it at 4000 bytes; a
// longer field is cut to a window around the caret by the platform, never rejected.
inline constexpr std::size_t kMaxSurroundingTextBytes = 4000;

// The focused field's text around the caret. `cursor` and `anchor` are UTF-8 byte offsets into
// `text` (equal when nothing is selected), the unit `ui::InputEvent::DeleteSurrounding` counts in.
struct TextInputSurrounding {
    std::string text;
    std::uint32_t cursor = 0;
    std::uint32_t anchor = 0;
};

} // namespace tessera::hal
