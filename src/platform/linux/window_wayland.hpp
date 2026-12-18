// SPDX-License-Identifier: MIT
//
// Wayland window backend factory (issue #155). The implementation lives in window_wayland.cpp; this
// header lets the platform call it without pulling wayland-client.

#pragma once

#include "tessera/hal/window.hpp"

#include <memory>

namespace tessera::hal::detail {

class WaylandConnection;
class WaylandOutputs;
class AppearanceState;

// Creates a toplevel on the platform's one wl_display and shared output/appearance sources, or
// nullptr when the descriptor is invalid, the connection is unusable, a required global is missing
// or the initial configure never arrived; one TESSERA_WINDOW_WAYLAND_UNSUPPORTED diagnostic is
// printed in that case.
std::unique_ptr<Window> create_wayland_window(WaylandConnection& connection,
                                              WaylandOutputs& outputs, AppearanceState& appearance,
                                              const WindowDesc& desc);

} // namespace tessera::hal::detail
