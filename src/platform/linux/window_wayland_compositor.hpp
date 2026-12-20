// SPDX-License-Identifier: MIT

// The process-level Wayland compositor object (ADR-146 section 7, landing 5 follow-up, issue
// #1854): one `wl_registry` on the platform's shared `wl_display` binds `wl_compositor`,
// `wl_subcompositor` and, when advertised, `wp_viewporter`/`wp_alpha_modifier_v1`. Every window's
// layers are child surfaces of that window's `wl_surface`.
//
// The seam header (`tessera/hal/compositor_layer.hpp`) names no OS type; this internal header names
// none either, so `platform_wayland.cpp` can create the object without the Wayland include paths.

#pragma once

#include "tessera/hal/compositor_layer.hpp"

#include <memory>

namespace tessera::hal::detail {

class WaylandConnection;

// What the compositor's registry found. The layer backend reports an unadvertised optional protocol
// instead of faking the field; a missing `wl_subcompositor` makes layer creation unsupported.
struct WaylandCompositorCapabilities {
    bool subcompositor = false;
    bool viewporter = false;
    bool alpha_modifier = false;
};

// Creates the process's compositor object on `connection`'s display, or null when there is no
// display. The object binds its globals lazily (during dispatch) and outlives every window.
[[nodiscard]] std::unique_ptr<Compositor> create_wayland_compositor(WaylandConnection& connection);

// Test/diagnostics introspection. The argument must be the object returned by
// `create_wayland_compositor` (the platform's `compositor()`).
[[nodiscard]] WaylandCompositorCapabilities
wayland_compositor_capabilities(const Compositor& compositor) noexcept;

} // namespace tessera::hal::detail
