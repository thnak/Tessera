// SPDX-License-Identifier: MIT
//
// Win32 window backend factory (ADR-142). The implementation lives in window.cpp; this header
// lets the platform call it without pulling the window internals into the platform TU.

#pragma once

#include "tessera/hal/window.hpp"

#include <memory>

namespace tessera::hal::detail {

class Win32Connection;

// Creates a Win32 window on the platform's one connection, or nullptr when the descriptor is
// invalid or the connection is unusable.
std::unique_ptr<Window> create_win32_window(Win32Connection& connection, const WindowDesc& desc);

} // namespace tessera::hal::detail
