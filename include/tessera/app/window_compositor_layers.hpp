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

#include <memory>

namespace tessera::app {

class WindowHost;
class CompositorLayerProducer;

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

    // Creates the app-facing producer that owns this layer's presentation swapchain, bound to the
    // host's current RHI device (see compositor_layer_producer.hpp). Null for an unknown id or a
    // host with no device. The producer is app-owned: it borrows the layer and the device, so
    // destroy it before either, and rebind it after a device-loss recovery replaces the device.
    [[nodiscard]] std::unique_ptr<CompositorLayerProducer> producer(hal::LayerId id) const;

private:
    WindowHost* host_ = nullptr;
};

} // namespace tessera::app
