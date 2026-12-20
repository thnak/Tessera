// SPDX-License-Identifier: MIT

// The Wayland OS-compositor layer backing against a real compositor (ADR-146 section 7, landing 5
// follow-up, issue #1854).
//
// A local headless run is the documented setup: `weston --backend=headless-backend.so` with
// WAYLAND_DISPLAY and XDG_RUNTIME_DIR pointing at its socket. Without a compositor the test skips
// with a diagnostic, exactly like the window smoke test, so the ctest entry is meaningful on a
// Wayland desktop, under headless weston, and in CI where it skips.
//
// What a client can prove through the protocol: the layer creates a child surface and subsurface,
// a present and a hide flush without a protocol error, and the shared connection stays healthy.
// The exact requests the server receives are asserted deterministically by
// `window_wayland_layers_fake_tests`, which is the fake-compositor half of the same contract.

#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "window_wayland_compositor.hpp"

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <unistd.h>
#include <wayland-client.h>

namespace {

using tessera::hal::CompositorLayerDesc;
using tessera::hal::LayerAlphaMode;
using tessera::hal::LayerExtent;
using tessera::hal::LayerHitTestPolicy;
using tessera::hal::LayerTransform;

int failures = 0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "window_wayland_layers: " << message << "\n";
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
            << "window_wayland_layers: skipped (no Wayland compositor: WAYLAND_DISPLAY is not "
               "set)\n";
        return 0;
    }
    setenv("TESSERA_WINDOW_BACKEND", "wayland", 1);

    tessera::hal::WindowDesc desc;
    desc.title =
        "Tessera Wayland layer test " + std::to_string(static_cast<unsigned long>(getpid()));
    desc.width = 320;
    desc.height = 200;
    desc.visible = false;

    auto platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
    if (platform == nullptr) {
        tessera::testing::out() << "window_wayland_layers: skipped (no platform)\n";
        return 0;
    }
    auto window = platform->create_window(desc);
    if (window == nullptr) {
        tessera::testing::out()
            << "window_wayland_layers: skipped (no Wayland compositor: connection failed)\n";
        return 0;
    }
    tessera::hal::Compositor* compositor = platform->compositor();
    if (!expect(compositor != nullptr, "the Wayland platform reports a compositor")) {
        return 1;
    }
    const auto capabilities = tessera::hal::detail::wayland_compositor_capabilities(*compositor);
    if (!capabilities.subcompositor) {
        // The honest boundary: a compositor without wl_subcompositor cannot express a layer, and
        // the seam's documented answer is the in-target fallback.
        tessera::testing::out()
            << "window_wayland_layers: skipped (the compositor advertises no wl_subcompositor)\n";
        return 0;
    }
    tessera::testing::out() << "window_wayland_layers: viewporter="
                            << (capabilities.viewporter ? "yes" : "no")
                            << " alpha-modifier=" << (capabilities.alpha_modifier ? "yes" : "no")
                            << "\n";

    CompositorLayerDesc layer_desc;
    layer_desc.extent = LayerExtent{64, 32};
    layer_desc.alpha = LayerAlphaMode::Opaque;
    layer_desc.z_order = 1;
    layer_desc.hit_test = LayerHitTestPolicy::PassThrough;
    layer_desc.transform.offset_x_px = 12.0f;
    layer_desc.transform.offset_y_px = 8.0f;
    auto layer = compositor->create_layer(*window, layer_desc);
    if (!layer) {
        tessera::testing::out()
            << "window_wayland_layers: skipped (the compositor refused the layer)\n";
        return 0;
    }
    if (!expect((*layer)->present_handle().window != window->native_handle().window,
                "the layer has its own wl_surface") ||
        !expect((*layer)->present_handle().display == window->native_handle().display,
                "the layer presents through the shared display")) {
        return 1;
    }
    expect(roundtrip(*window), "creating the layer and subsurface is accepted");

    (*layer)->present();
    expect(roundtrip(*window), "a layer present is a synchronized commit with the parent");

    // A transform with a scale needs viewporter on the wire; without it the layer keeps its 1:1
    // placement (the seam's answer) and the present still succeeds.
    LayerTransform scaled;
    scaled.offset_x_px = 12.0f;
    scaled.offset_y_px = 8.0f;
    scaled.scale_x = 2.0f;
    scaled.scale_y = 2.0f;
    expect((*layer)->set_transform(scaled), "a finite scale transform is accepted");
    (*layer)->present();
    expect(roundtrip(*window), "a scaled present is accepted where viewporter is bound");

    // Opacity needs wp_alpha_modifier_v1; where it is absent the layer stays opaque (recorded in
    // the desc) and the present must still succeed.
    expect((*layer)->set_opacity(0.5f), "opacity is accepted");
    (*layer)->present();
    expect(roundtrip(*window), "an opacity present is accepted");

    (*layer)->set_visible(false);
    expect(roundtrip(*window), "hiding commits a null buffer without a protocol error");
    (*layer)->present();
    expect(roundtrip(*window), "a hidden present sends nothing and keeps the connection healthy");

    (*layer)->set_visible(true);
    (*layer)->set_z_order(-1);
    (*layer)->present();
    expect(roundtrip(*window), "a negative z-order present is accepted");

    layer->reset();
    expect(roundtrip(*window), "destroying the layer tears down its sub-surface cleanly");

    if (failures == 0) {
        tessera::testing::out() << "window_wayland_layers: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
