// SPDX-License-Identifier: MIT
//
// X11 window backend factory (issue #155). The X11 implementation lives in window.cpp; this tiny
// header lets the platform call it without including Xlib.

#pragma once

#include "tessera/hal/window.hpp"

#include <memory>

namespace tessera::hal::detail {

class X11Connection;

// Creates an X11 window on the platform's one connection, or nullptr when the descriptor is
// invalid or the connection is unusable.
std::unique_ptr<Window> create_x11_window(X11Connection& connection, const WindowDesc& desc);

} // namespace tessera::hal::detail
