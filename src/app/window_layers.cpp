// SPDX-License-Identifier: MIT

// The window-side half of the OS-compositor layer seam (ADR-146 section 4, landing 5, issue
// #1854): creating a layer through the process platform's compositor and owning it in the window's
// registry. A platform without a compositor (X11, Web/Wasm) refuses with an invalid id and one
// diagnostic; the caller composites the special surface in the UI target instead.

#include "tessera/app/compositor_layer_producer.hpp"
#include "tessera/app/window_compositor_layers.hpp"
#include "tessera/hal/platform.hpp"
#include "window_impl.hpp"

#include <cstdio>
#include <string_view>
#include <utility>

namespace tessera::app {

namespace hal = tessera::hal;

namespace {

void report_unsupported(detail::WindowLayersState& state, hal::CompositorError error) {
    if (state.unsupported_reported) {
        return;
    }
    state.unsupported_reported = true;
    const std::string_view reason = hal::to_string(error);
    std::fprintf(stderr,
                 "TESSERA_COMPOSITOR_LAYER_UNSUPPORTED: %.*s; the special surface stays in the "
                 "UI target\n",
                 static_cast<int>(reason.size()), reason.data());
}

} // namespace

WindowCompositorLayers WindowHost::compositor_layers() noexcept {
    return WindowCompositorLayers{this};
}

hal::LayerId WindowCompositorLayers::create(const hal::CompositorLayerDesc& desc) const {
    if (host_ == nullptr || host_->impl_ == nullptr) {
        return hal::kInvalidLayerId;
    }
    WindowHost::Impl& impl = *host_->impl_;
    if (impl.window == nullptr || impl.group == nullptr) {
        return hal::kInvalidLayerId;
    }
    hal::Platform* const platform = impl.group->platform();
    hal::Compositor* const compositor = platform != nullptr ? platform->compositor() : nullptr;
    if (compositor == nullptr) {
        report_unsupported(impl.layers, hal::CompositorError::Unsupported);
        return hal::kInvalidLayerId;
    }
    auto layer = compositor->create_layer(*impl.window, desc);
    if (!layer) {
        report_unsupported(impl.layers, layer.error());
        return hal::kInvalidLayerId;
    }
    return impl.layers.registry.add(std::move(*layer));
}

bool WindowCompositorLayers::destroy(hal::LayerId id) const {
    return host_ != nullptr && host_->impl_ != nullptr && host_->impl_->layers.registry.remove(id);
}

hal::CompositorLayer* WindowCompositorLayers::find(hal::LayerId id) const noexcept {
    if (host_ == nullptr || host_->impl_ == nullptr) {
        return nullptr;
    }
    return host_->impl_->layers.registry.find(id);
}

bool WindowCompositorLayers::mark_dirty(hal::LayerId id) const {
    if (host_ == nullptr || host_->impl_ == nullptr) {
        return false;
    }
    return host_->impl_->layers.registry.mark_dirty(id);
}

std::unique_ptr<CompositorLayerProducer> WindowCompositorLayers::producer(hal::LayerId id) const {
    if (host_ == nullptr || host_->impl_ == nullptr) {
        return nullptr;
    }
    // Read the device through the public accessor, never the Impl's cached view: a recovery
    // replaces the group's device object, and the producer must bind whatever is current now.
    rendering::rhi::Device* const device = host_->device();
    hal::CompositorLayer* const layer = host_->impl_->layers.registry.find(id);
    if (device == nullptr || layer == nullptr) {
        return nullptr;
    }
    return std::make_unique<CompositorLayerProducer>(*device, *layer);
}

} // namespace tessera::app
