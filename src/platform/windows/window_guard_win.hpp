// SPDX-License-Identifier: MIT
//
// Exception boundary for a Win32 window procedure. Unwinding an exception through user32 frames
// ends the process with a fast-fail (0xc0000409), and a window dragged to a tiny size was one such
// path. A failed handler degrades to the default behaviour for that one message; the next message
// and the next frame start clean.

#pragma once

#include <windows.h>

namespace tessera::hal::detail {

template<typename Handler>
LRESULT win32_guarded_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
                              Handler&& handler) noexcept {
    try {
        return handler();
    } catch (...) {
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

} // namespace tessera::hal::detail
