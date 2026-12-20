// SPDX-License-Identifier: MIT
//
// Wayland window smoke test (issue #155): open a window, observe the first compositor configure,
// present a frame (request a redraw / poll), close it, and see the Close event delivered.
//
// It skips with a diagnostic on a box without a Wayland compositor - that is the documented
// behaviour of the acceptance criterion ("skipped, with a diagnostic, where no compositor exists"),
// so the same ctest entry is meaningful on a Wayland desktop, under a headless weston, and in CI
// where the test simply skips.
//
// The presentation half (Vulkan swapchain + one presented frame on the Wayland surface) is
// tests/gpu/vulkan/vulkan_swapchain_wayland_tests.cpp; this file is the window-only gate and needs
// no GPU.

#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unistd.h>

namespace {

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "window_wayland: " << message << "\n";
    }
    return condition;
}

bool contains_event(const std::array<tessera::hal::WindowEvent, 32>& events, std::size_t count,
                    tessera::hal::WindowEventType type) {
    for (std::size_t i = 0; i < count; ++i) {
        if (events[i].type == type) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    using tessera::hal::WindowEvent;
    using tessera::hal::WindowEventType;
    using tessera::hal::WindowMetrics;

    // A Wayland session is named by WAYLAND_DISPLAY. Without it the compositor cannot be reached at
    // all, which is the "no compositor" skip, not a failure.
    const char* wayland_display = std::getenv("WAYLAND_DISPLAY");
    if (wayland_display == nullptr || wayland_display[0] == '\0') {
        tessera::testing::out()
            << "window_wayland: skipped (no Wayland compositor: WAYLAND_DISPLAY is not set)\n";
        return 0;
    }
    // Pin the backend: on a Wayland desktop the selector would pick Wayland anyway, and under
    // XWayland-only CI there is no Wayland to pick. Pinning makes the failure mode a clear skip
    // instead of silently testing the X11 backend.
    setenv("TESSERA_WINDOW_BACKEND", "wayland", 1);

    tessera::hal::WindowDesc desc;
    desc.title =
        "Tessera Wayland window test " + std::to_string(static_cast<unsigned long>(getpid()));
    desc.width = 320;
    desc.height = 200;
    desc.visible = false;

    auto platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
    if (platform == nullptr) {
        tessera::testing::out() << "window_wayland: skipped (no platform)\n";
        return 0;
    }
    auto window = platform->create_window(desc);
    if (window == nullptr) {
        // create_window() already printed TESSERA_WINDOW_WAYLAND_UNSUPPORTED with the reason.
        tessera::testing::out()
            << "window_wayland: skipped (no Wayland compositor: connection failed)\n";
        return 0;
    }
    // Issue #1852: the display fd is the roundtrip source a host loop adds beside the wake handle,
    // so compositor input ends its wait instead of only the timeout. The manual and Win32 paths
    // have no such fd.
    const tessera::hal::WakeHandle input = platform->input_wake_handle();
    if (!expect(input.fd >= 0, "the Wayland platform exposes its display as the input wake fd") ||
        !expect(input.os_event == nullptr, "the Wayland input wake is an fd, not an OS event")) {
        return 1;
    }
    if (!expect(!platform->supports_infinite_wait(),
                "the Wayland platform keeps the bounded idle clamp") ||
        !expect(window->window_system() == tessera::hal::WindowSystem::Wayland,
                "the backend reports the Wayland window system")) {
        return 1;
    }

    // The compositor owns the size: the metrics must report a non-zero logical size after the
    // initial configure sequence, and the surface/display pair the renderer presents through must
    // be non-null.
    const WindowMetrics initial = window->metrics();
    if (!expect(initial.logical_width > 0 && initial.logical_height > 0,
                "the first configure yields a non-zero logical size") ||
        !expect(initial.physical_width == initial.logical_width &&
                    initial.physical_height == initial.logical_height,
                "logical and physical size agree at integer scale 1.0") ||
        !expect(initial.dpi_scale == 1.0f, "the documented scale-1.0 answer is reported") ||
        !expect(!initial.focused && !initial.occluded && !initial.minimized,
                "a freshly created window reports no lifecycle state") ||
        !expect(!initial.fullscreen,
                "a toplevel is not full-screen unless the compositor says so")) {
        return 2;
    }
    const tessera::hal::NativeWindowHandle native = window->native_handle();
    if (!expect(native.display != nullptr && native.window != nullptr,
                "the wl_display/wl_surface pair is published for the renderer")) {
        return 3;
    }
    // The platform exposes the bound wl_outputs as the display topology; each listed refresh is
    // measured (a sane rate) or recorded as the documented assumed fallback. The window itself
    // reports no active display id yet, so the creation-time resolved refresh stays unknown.
    std::array<tessera::hal::DisplayInfo, tessera::hal::kMaxDisplays> displays{};
    const std::size_t display_count = platform->displays(displays);
    bool topology_sane = true;
    for (std::size_t index = 0; index < display_count; ++index) {
        topology_sane =
            topology_sane && (displays[index].refresh_hz_assumed ||
                              (displays[index].refresh_hz >= tessera::hal::kMinDisplayRefreshHz &&
                               displays[index].refresh_hz <= tessera::hal::kMaxDisplayRefreshHz));
    }
    const tessera::hal::DisplayInfo* active = tessera::hal::find_display(
        std::span<const tessera::hal::DisplayInfo>(displays.data(), display_count),
        initial.display);
    const double refresh_hz = active != nullptr && !active->refresh_hz_assumed
                                  ? static_cast<double>(active->refresh_hz)
                                  : tessera::hal::kUnknownRefreshHz;
    if (!expect(topology_sane,
                "the platform topology reports measured or assumed refresh values") ||
        !expect(refresh_hz == tessera::hal::kUnknownRefreshHz,
                "the window's creation refresh is unknown without an active display id")) {
        return 4;
    }

    // Creation-time configure traffic is state, not events.
    std::array<WindowEvent, 32> events{};
    std::size_t count = 0;
    if (!expect(window->poll_events(events) == 0, "creation records no event")) {
        return 5;
    }

    // Open: the surface becomes logically visible and the redraw request is honoured through the
    // wait/poll wake. Wayland has no invalidation request, so the HAL's normalized redraw flag is
    // what wakes the loop; the frame itself is presented by the renderer.
    window->show();
    window->request_redraw();
    const double start = tessera::hal::steady_now_seconds();
    (void)platform->pump(1.0);
    const double elapsed = tessera::hal::steady_now_seconds() - start;
    if (!expect(elapsed < 0.5, "request_redraw wakes the platform wait early") ||
        !expect(elapsed < 2.0, "the wake is bounded")) {
        return 6;
    }
    // One bounded poll drains whatever the compositor sent for the map (a configure, an activated
    // state) without ever blocking. A compositor is free to map without sending a second configure,
    // so no event is a valid outcome here; what must hold is that the poll never blocks and the
    // window keeps a consistent size.
    count = window->poll_events(events);
    if (!expect(window->metrics().logical_width > 0,
                "the window keeps a valid size after mapping")) {
        return 7;
    }
    (void)count;

    // An idle window times out instead of spinning, and a negative timeout degrades to a poll.
    const double idle_start = tessera::hal::steady_now_seconds();
    (void)platform->pump(0.03);
    const double idle_elapsed = tessera::hal::steady_now_seconds() - idle_start;
    if (!expect(window->poll_events(events) == 0, "an idle wait reports no event") ||
        !expect(idle_elapsed >= 0.02, "the idle wait parks for the timeout") ||
        !expect(idle_elapsed < 2.0, "the idle wait is bounded")) {
        return 8;
    }
    const double neg_start = tessera::hal::steady_now_seconds();
    (void)platform->pump(-1.0);
    if (!expect(window->poll_events(events) == 0, "a negative timeout reports no event") ||
        !expect(tessera::hal::steady_now_seconds() - neg_start < 2.0,
                "a negative timeout returns immediately")) {
        return 9;
    }

    // Close: Window::close() enqueues the normalized Close event, and the next poll delivers it
    // exactly once. A second close is a no-op (the same contract the X11 backend has).
    window->close();
    count = window->poll_events(events);
    if (!expect(count > 0 && contains_event(events, count, WindowEventType::Close),
                "close() produces a Close event")) {
        return 10;
    }
    window->close();
    if (!expect(window->poll_events(events) == 0, "a second close is a no-op")) {
        return 11;
    }

    // OS appearance (issue #187): a Wayland session reads the same session-wide settings portal the
    // X11 backend does, because the portal is not an X11 facility. This box may have no portal at
    // all, so the assertion is the CONTRACT, not a value: the snapshot is always a valid normalized
    // preference, and an unanswered source reports the documented fallback with its assumption bit
    // rather than a guess presented as a measurement.
    const tessera::hal::AppearancePreference appearance = platform->appearance();
    if (!expect(tessera::hal::color_scheme_preference_is_known(appearance.color_scheme),
                "the appearance snapshot holds a known color-scheme value")) {
        return 13;
    }
    // A source that did not answer must say so. `Unspecified` is the documented "did not answer"
    // value, and the assumption bit must be set with it; a real answer clears it. Either way the
    // pair is consistent, which is the property a consumer relies on (ADR-023 rule 7).
    const bool unspecified =
        appearance.color_scheme == tessera::hal::ColorSchemePreference::Unspecified;
    if (!expect(!unspecified || appearance.assumed.color_scheme == 1,
                "an unanswered color scheme carries its assumption bit")) {
        return 14;
    }
    // The event half: a settings change must arrive as the normalized ThemeChanged on this backend
    // too. A box with no portal produces no change, which is a pass, so this only drains.
    (void)window->poll_events(events);

    const WindowMetrics final_metrics = window->metrics();
    window.reset();

    // An invalid descriptor is rejected before any compositor object exists.
    tessera::hal::WindowDesc invalid = desc;
    invalid.width = 0;
    if (!expect(platform->create_window(invalid) == nullptr, "zero width is rejected")) {
        return 12;
    }

    tessera::testing::out() << "window_wayland: ok (" << initial.logical_width << "x"
                            << initial.logical_height << " on "
                            << (wayland_display != nullptr ? wayland_display : "?") << ", final "
                            << final_metrics.logical_width << "x" << final_metrics.logical_height
                            << ")\n";
    return 0;
}
