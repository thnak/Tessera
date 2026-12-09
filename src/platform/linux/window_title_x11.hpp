// SPDX-License-Identifier: MIT

#pragma once

#include <X11/Xlib.h>
#include <string_view>
#include <thread>

namespace tessera::hal::detail {

// Replaces an X11 window's title: `WM_NAME` for legacy managers and the UTF-8 `_NET_WM_NAME` every
// current one reads (`useDocumentTitle`). Its own file because window.cpp is at its size limit.
// Ignores a null display or window, and a call from a thread other than `owner` (Xlib is not
// thread-safe).
void x11_set_title(Display* display, ::Window window, std::thread::id owner,
                   std::string_view title);

} // namespace tessera::hal::detail
