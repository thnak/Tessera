// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/hal/text_input.hpp"
#include "win32_input.hpp"
#include "win32_tsf.hpp"

// A Win32 window's text-input context (issue #1894): the TSF session the focused field's text
// store lives in, plus the IMM32 fallback anchoring for input methods that bypass TSF. The
// window forwards the `hal::Window` text-input calls here; this class converts the logical
// pixels the application publishes into the client physical pixels both paths want.

namespace tessera::hal::detail {

class Win32TextInput {
public:
    // Starts the TSF session; when it is available the translator stops reporting WM_IME_*.
    void attach(HWND window, Win32InputTranslator& input);
    void detach(Win32InputTranslator& input);

    void set_active(bool active);
    void set_surrounding(const TextInputSurrounding& surrounding);
    void set_rect(const TextInputRect& rect);
    // The window's input scope (password, number, ...), which TSF and the touch keyboard read.
    void set_purpose(TextInputPurpose purpose);

private:
    HWND window_ = nullptr;
    win32::TsfSession tsf_;
};

} // namespace tessera::hal::detail
