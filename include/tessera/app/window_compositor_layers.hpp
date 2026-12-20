// SPDX-License-Identifier: MIT

// The window's OS-compositor layer stack (ADR-146 section 4, landing 5, issue #1854).
//
// Ordinary UI renders into one window target; only a special surface may become a separate OS
// layer. `WindowHost::compositor_layers()` returns this handle: `create` asks the process
// platform's compositor for a layer associated with the window's surface, and the window owns it,
// so `destroy` (or destroying the window) destroys the OS object. `mark_dirty` schedules a frame
// that presents the layer; when the UI target has nothing to present the frame is layer-only and no
// UI pixels are acquired, painted or presented. An unchanged or hidden layer presents nothing, and
// a platform with no compositor returns an invalid id and reports once (the documented in-target
// fallback).

#pragma once

#include "tessera/hal/compositor_layer.hpp"

namespace tessera::app {

class WindowHost;

class WindowCompositorLayers {
public:
    WindowCompositorLayers() = default;
    explicit WindowCompositorLayers(WindowHost* host) noexcept
        : host_(host) {}

    [[nodiscard]] hal::LayerId create(const hal::CompositorLayerDesc& desc) const;
    bool destroy(hal::LayerId id) const;
    // The live layer for direct updates (visibility, opacity, transform, z-order, extent); null for
    // an unknown id. Borrowed for the layer's lifetime.
    [[nodiscard]] hal::CompositorLayer* find(hal::LayerId id) const noexcept;
    bool mark_dirty(hal::LayerId id) const;

private:
    WindowHost* host_ = nullptr;
};

} // namespace tessera::app
