// SPDX-License-Identifier: MIT
//
// The OS-compositor layer producer end to end on a real Wayland compositor (ADR-146 section 7,
// landing 5 follow-up, issue #1854): create a window, a layer on its surface, a Vulkan device bound
// to the Wayland surface family, then drive the producer exactly as an app does - acquire the
// layer's image, render a frame into it, present it, and let the layer commit its synchronized
// subsurface with the parent. Verified headless under `weston --backend=headless-backend.so` with
// lavapipe, which is how ci/gpu_tests drives the other Wayland smoke tests.
//
// Skips (exit 0, "skipped" line) when there is no compositor, no Vulkan device, no
// VK_KHR_wayland_surface, or the compositor advertises no wl_subcompositor (the documented
// in-target fallback).

#include "tessera/app/compositor_layer_producer.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string>
#include <unistd.h>
#include <wayland-client.h>

namespace {

using tessera::hal::CompositorLayer;
using tessera::hal::CompositorLayerDesc;
using tessera::hal::LayerAlphaMode;
using tessera::hal::LayerExtent;
using tessera::hal::LayerHitTestPolicy;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "compositor_layer_producer_wayland: " << message << "\n";
        ++failures;
    }
    return condition;
}

bool roundtrip(tessera::hal::Window& window) {
    auto* display = static_cast<wl_display*>(window.native_handle().display);
    return display != nullptr && wl_display_roundtrip(display) >= 0;
}

} // namespace

int main() {
    const char* wayland_display = std::getenv("WAYLAND_DISPLAY");
    if (wayland_display == nullptr || wayland_display[0] == '\0') {
        tessera::testing::out()
            << "compositor_layer_producer_wayland: skipped (no Wayland compositor: "
               "WAYLAND_DISPLAY is not set)\n";
        return 0;
    }
    setenv("TESSERA_WINDOW_BACKEND", "wayland", 1);

    tessera::hal::WindowDesc window_desc;
    window_desc.title = "Tessera Wayland layer producer test " +
                        std::to_string(static_cast<unsigned long>(getpid()));
    window_desc.width = 320;
    window_desc.height = 200;
    window_desc.visible = false;

    auto platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
    auto window = platform != nullptr ? platform->create_window(window_desc) : nullptr;
    if (window == nullptr) {
        tessera::testing::out()
            << "compositor_layer_producer_wayland: skipped (no Wayland compositor: window "
               "creation failed)\n";
        return 0;
    }
    tessera::hal::Compositor* const compositor = platform->compositor();
    if (compositor == nullptr) {
        tessera::testing::out()
            << "compositor_layer_producer_wayland: skipped (the platform reports no compositor)\n";
        return 0;
    }

    CompositorLayerDesc layer_desc;
    layer_desc.extent = LayerExtent{64, 32};
    layer_desc.alpha = LayerAlphaMode::Premultiplied;
    layer_desc.z_order = 1;
    layer_desc.hit_test = LayerHitTestPolicy::PassThrough;
    layer_desc.transform.offset_x_px = 12.0f;
    layer_desc.transform.offset_y_px = 8.0f;
    auto layer = compositor->create_layer(*window, layer_desc);
    if (!layer) {
        tessera::testing::out()
            << "compositor_layer_producer_wayland: skipped (the compositor refused the layer)\n";
        return 0;
    }
    const tessera::hal::NativeWindowHandle layer_handle = (*layer)->present_handle();
    if (!expect(layer_handle.display != nullptr && layer_handle.window != nullptr,
                "the layer publishes its own wl_surface and the shared display") ||
        !expect(layer_handle.window != window->native_handle().window,
                "the layer surface is distinct from the window surface")) {
        return 1;
    }

    tessera::rendering::rhi::DeviceDesc device_desc;
    device_desc.backend = tessera::rendering::rhi::Backend::Vulkan;
    device_desc.validation = true;
    // Pin the surface family: a Wayland session with DISPLAY set (XWayland) must not resolve to
    // Xlib and reject the layer's wl_surface.
    device_desc.surface = tessera::rendering::rhi::SurfacePlatform::Wayland;

    std::unique_ptr<tessera::rendering::rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "compositor_layer_producer_wayland: skipped (Vulkan device "
                                   "unavailable: "
                                << error.what() << ")\n";
        return 0;
    }

    tessera::app::CompositorLayerProducer producer(*device, **layer);

    // The window must be mapped for the synchronized subsurface's parent commit to be accepted.
    window->show();
    window->request_redraw();

    const auto image = producer.acquire(1000);
    if (!image) {
        if (image.error() == tessera::rendering::rhi::SwapchainError::NotSupported) {
            tessera::testing::out()
                << "compositor_layer_producer_wayland: skipped (the driver does not expose "
                   "VK_KHR_wayland_surface for the layer)\n";
            return 0;
        }
        tessera::testing::err() << "compositor_layer_producer_wayland: acquire failed\n";
        return 2;
    }
    if (!expect(producer.target_creations() == 1, "the producer created one target")) {
        return 3;
    }
    tessera::rendering::rhi::RenderTarget* const target = producer.image_target(*image);
    if (!expect(target != nullptr && target->presentable(),
                "the acquired layer image has a presentable render target")) {
        return 4;
    }

    // Render one frame into the layer's image with a clear pass (the simplest command the RHI
    // records), then present it; the layer commit applies the synchronized subsurface state.
    {
        auto commands = device->create_command_list();
        tessera::rendering::rhi::RenderTargetDesc pass;
        pass.extent = target->extent();
        pass.format = target->format();
        pass.load_op = tessera::rendering::rhi::LoadOp::Clear;
        pass.store_op = tessera::rendering::rhi::StoreOp::Store;
        pass.clear_color = tessera::rendering::rhi::rgba8(56, 189, 248, 255);
        commands->begin_render_pass(*target, pass);
        commands->end_render_pass();
        commands->submit();
    }
    const auto presented = producer.present(*image);
    const bool present_ok =
        presented || presented.error() == tessera::rendering::rhi::SwapchainError::Suboptimal;
    if (!expect(present_ok, "the layer image presents on its own surface")) {
        return 5;
    }
    if (!expect(producer.acquire_count() == 1 && producer.present_count() == 1,
                "one acquire and one present were counted")) {
        return 6;
    }

    (*layer)->present();
    if (!expect(roundtrip(*window), "the layer and parent commits reach the compositor cleanly")) {
        return 7;
    }

    // Hiding commits a null-buffer child and the parent; a hidden present then does nothing.
    (*layer)->set_visible(false);
    (*layer)->present();
    if (!expect(roundtrip(*window), "hiding the layer commits without a protocol error")) {
        return 8;
    }
    (*layer)->set_visible(true);
    (*layer)->present();
    if (!expect(roundtrip(*window), "showing the layer commits without a protocol error")) {
        return 9;
    }

    device->wait_idle();

    window->close();
    std::array<tessera::hal::WindowEvent, 32> events{};
    bool close_seen = false;
    for (std::size_t i = 0; i < 100 && !close_seen; ++i) {
        const std::size_t count = window->poll_events(events);
        for (std::size_t event = 0; event < count; ++event) {
            close_seen = close_seen || events[event].type == tessera::hal::WindowEventType::Close;
        }
    }
    expect(close_seen, "the window closes through the HAL contract");

    if (failures == 0) {
        tessera::testing::out() << "compositor_layer_producer_wayland: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
