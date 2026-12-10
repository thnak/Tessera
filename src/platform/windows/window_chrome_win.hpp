// SPDX-License-Identifier: MIT

#pragma once

// The DWM half of the chrome request (window-chrome-v1.md sections 3.3 and 5): dark/light frame and
// the caption/text colours of the system title bar. Lives outside window.cpp (file-size limit).

#include "tessera/hal/chrome.hpp"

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

// Applies `request` to a hidden window. `Applied` when every attribute the request needs took
// effect, `Partial` when an older Windows build ignored one (the dark-mode attribute needs Windows
// 10 2004, the caption/text colours Windows 11 22H2); the OS default chrome then stays for that
// attribute. Never blocks and never fails startup. A null window is `Skipped`.
[[nodiscard]] ChromeResult win32_apply_chrome(HWND window, const ChromeRequest& request) noexcept;

} // namespace tessera::hal::detail
