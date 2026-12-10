// SPDX-License-Identifier: MIT

#pragma once

// The OS-derived half of `Win32Window::metrics()`, outside window.cpp's size budget: the client
// size, DPI and the window state Windows resolved. The window class adds the state it owns itself
// (focus, backdrop, caption regions, cursor).

#include "tessera/hal/window.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include <windows.h>

namespace tessera::hal::detail {

// Fills sizes, DPI, minimized/maximized/full-screen and the display capabilities from `window`.
// The state is what Windows resolved, not the last request: an F11 handled elsewhere, a window menu
// toggle or a snapped-away window all answer truthfully. Returns false when the client rectangle
// cannot be read (the metrics keep their zero size).
bool fill_win32_window_state(HWND window, WindowMetrics& metrics);

} // namespace tessera::hal::detail
