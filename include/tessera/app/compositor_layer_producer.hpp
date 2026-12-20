// SPDX-License-Identifier: MIT

// The app-facing producer for one OS-compositor layer (ADR-146 section 7, landing 5 follow-up,
// issue #1854): it owns the layer's RHI presentation surface and the acquire/present loop an app
// runs to put pixels on it.
//
// A layer's `present_handle()` is the same opaque `NativeWindowHandle` a window hands the RHI, so
// the existing swapchain path builds the layer's surface with no new RHI concept: the producer is a
// thin owner of that swapchain. The flow an app runs each time its special-surface content changes
// is:
//
//   auto producer = host.compositor_layers().producer(layer_id);   // host's device + layer
//   auto image = producer->acquire();                              // a target ready to render
//   // record the app's own commands into producer->image_target(*image)
//   (void)producer->present(*image);                               // queue the layer buffer
//   (void)host.compositor_layers().mark_dirty(layer_id);           // the driver presents it
//
// `mark_dirty` is what lets the driver's layer-only frame call `CompositorLayer::present()` (the
// OS commit), so the producer never presents the UI target and never runs a frame itself. With no
// layers registered the driver behaviour is byte-identical to the plain configuration.
//
// Header-only and allocation-free on the acquire/present path: a swapchain is created lazily on
// the first acquire and recreated only after a resize or a device loss. Every method is UI-thread
// only, like the layer it drives.

#pragma once

#include "tessera/hal/compositor_layer.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/swapchain.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <utility>

namespace tessera::app {

// Owns one layer's presentation swapchain. The device and layer are borrowed and must outlive the
// producer; after a device-loss recovery the app rebinds the (possibly replaced) device and lets
// the next acquire recreate the target lazily from the layer's recovered handle.
class CompositorLayerProducer {
public:
    CompositorLayerProducer(rendering::rhi::Device& device, hal::CompositorLayer& layer) noexcept
        : device_(&device),
          layer_(&layer) {}
    ~CompositorLayerProducer() = default;

    CompositorLayerProducer(const CompositorLayerProducer&) = delete;
    CompositorLayerProducer& operator=(const CompositorLayerProducer&) = delete;

    // Creates the presentation swapchain if it is absent or its extent no longer matches the
    // layer's. False when the layer currently has no presentation handle (a pending device-loss
    // recreation) or the device refuses the surface; the caller skips the layer this frame.
    [[nodiscard]] bool ensure_target() {
        if (layer_ == nullptr || device_ == nullptr) {
            return false;
        }
        const hal::CompositorLayerDesc& desc = layer_->desc();
        const rendering::rhi::Extent2D wanted{desc.extent.width, desc.extent.height};
        if (wanted.width == 0 || wanted.height == 0) {
            return false;
        }
        if (swapchain_ == nullptr) {
            const hal::NativeWindowHandle handle = layer_->present_handle();
            // A null handle means the layer is between a device loss and its lazy recreation; the
            // next present/commit re-establishes it, so the producer waits rather than failing.
            if (handle.window == nullptr) {
                return false;
            }
            rendering::rhi::SwapchainDesc swap_desc;
            swap_desc.extent = wanted;
            swap_desc.image_count = 2;
            swap_desc.vsync = true;
            swap_desc.native_window = handle.window;
            swap_desc.native_display = handle.display;
            // The layer's alpha mode is the composite-mode request: opaque layers stay opaque, and
            // a premultiplied/straight layer asks the surface for per-pixel alpha (the swapchain
            // reports its actual mode, and a straight layer is refused by the Wayland backing
            // before it reaches here).
            swap_desc.per_pixel_alpha = desc.alpha != hal::LayerAlphaMode::Opaque;
            auto created = device_->create_swapchain(swap_desc);
            if (!created) {
                return false;
            }
            swapchain_ = std::move(*created);
            ++target_creations_;
            return true;
        }
        if (swapchain_->extent().width != wanted.width ||
            swapchain_->extent().height != wanted.height) {
            // The resize is adopted by the following acquire, which retries once (see acquire()).
            swapchain_->resize(wanted);
        }
        return true;
    }

    [[nodiscard]] bool target_ready() const noexcept {
        return swapchain_ != nullptr;
    }

    // Acquires one image of the layer's target, creating/recreating it on demand. OutOfDate from a
    // resize or a surface change is handled here (the swapchain already adopted the new extent, so
    // one retry acquires); DeviceLost/SurfaceLost release the target so the next call recreates it.
    [[nodiscard]] std::expected<std::uint32_t, rendering::rhi::SwapchainError>
    acquire(std::uint64_t timeout_ms = 0) {
        if (!ensure_target()) {
            return std::unexpected(rendering::rhi::SwapchainError::SurfaceLost);
        }
        auto image = swapchain_->acquire_next_image(timeout_ms);
        if (!image && image.error() == rendering::rhi::SwapchainError::OutOfDate) {
            // The backend recreated its resources and adopted the pending extent; the next acquire
            // returns an image.
            image = swapchain_->acquire_next_image(timeout_ms);
        }
        if (!image) {
            if (image.error() == rendering::rhi::SwapchainError::DeviceLost ||
                image.error() == rendering::rhi::SwapchainError::SurfaceLost) {
                drop_target();
            }
            return std::unexpected(image.error());
        }
        ++acquire_count_;
        return *image;
    }

    // The render target of an image returned by acquire(). Null when the backend cannot present or
    // the index is stale; a caller records its commands into it and presents that index.
    [[nodiscard]] rendering::rhi::RenderTarget* image_target(std::uint32_t image) {
        return swapchain_ != nullptr ? swapchain_->image_target(image) : nullptr;
    }

    // Presents an image acquired from this target. `Suboptimal` counts as presented (the image
    // reached the surface; recreate at a frame boundary), and any presentation error releases the
    // target so the next acquire recreates it. It never blocks.
    [[nodiscard]] std::expected<void, rendering::rhi::SwapchainError> present(std::uint32_t image) {
        if (swapchain_ == nullptr) {
            return std::unexpected(rendering::rhi::SwapchainError::SurfaceLost);
        }
        auto result = swapchain_->present(image);
        if (result || result.error() == rendering::rhi::SwapchainError::Suboptimal) {
            ++present_count_;
            // A Suboptimal present still asks for a new generation; recreate lazily.
            if (!result) {
                drop_target();
            }
        } else {
            drop_target();
        }
        return result;
    }

    // The GPU device was lost: drop the presentation target so the next acquire recreates it from
    // the layer's recovered handle. Never touches the device and never waits.
    void device_lost() noexcept {
        drop_target();
        ++device_losses_;
    }

    // Rebinds to the device a recovery installed (the group may replace the device object) and
    // drops the old generation's target. The pointer is borrowed and must outlive the producer.
    void rebind_device(rendering::rhi::Device& device) noexcept {
        device_ = &device;
        drop_target();
    }

    // Deterministic per-producer counters (one producer drives one layer), readable by tests and
    // diagnostics without reaching into the backend's swapchain.
    [[nodiscard]] std::uint32_t acquire_count() const noexcept {
        return acquire_count_;
    }
    [[nodiscard]] std::uint32_t present_count() const noexcept {
        return present_count_;
    }
    [[nodiscard]] std::uint32_t target_creations() const noexcept {
        return target_creations_;
    }
    [[nodiscard]] std::uint32_t device_losses() const noexcept {
        return device_losses_;
    }

private:
    void drop_target() noexcept {
        swapchain_.reset();
    }

    rendering::rhi::Device* device_ = nullptr;
    hal::CompositorLayer* layer_ = nullptr;
    std::unique_ptr<rendering::rhi::Swapchain> swapchain_;
    std::uint32_t acquire_count_ = 0;
    std::uint32_t present_count_ = 0;
    std::uint32_t target_creations_ = 0;
    std::uint32_t device_losses_ = 0;
};

} // namespace tessera::app
