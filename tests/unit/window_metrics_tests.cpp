// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/hal/window.hpp"

#include <cmath>
#include <iterator>
#include <type_traits>

namespace {

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "window_metrics: " << message << "\n";
    }
    return condition;
}

bool near(float value, float expected, float tolerance = 1.0e-6f) {
    return std::abs(value - expected) <= tolerance;
}

} // namespace

int main() {
    using tessera::hal::BackdropMaterial;
    using tessera::hal::Window;
    using tessera::hal::WindowBackdrop;
    using tessera::hal::WindowEvent;
    using tessera::hal::WindowEventType;
    using tessera::hal::WindowMetrics;

    static_assert(std::is_abstract_v<Window>, "Window must be a pure interface");
    static_assert(std::is_default_constructible_v<WindowMetrics>,
                  "WindowMetrics must be default-constructible");
    // The per-event footprint budget (docs/design/hal.md section 1.6). WindowMetrics is embedded in
    // WindowEvent, which the platform event ring and the pump path copy, and OsEvent copies it
    // again, so its size is a hot-path cost. The header has the same assertion; repeating it here
    // names the budget in the suite that documents the value type, and fails a build that changes
    // the layout.
    static_assert(sizeof(WindowMetrics) <= tessera::hal::kWindowMetricsSizeBudget,
                  "WindowMetrics must stay within kWindowMetricsSizeBudget");
    static_assert(tessera::hal::kWindowMetricsSizeBudget == 384,
                  "the documented WindowMetrics budget is 384 bytes");

    const WindowMetrics defaults;
    if (!expect(defaults.logical_width == 0 && defaults.logical_height == 0,
                "default logical size is zero") ||
        !expect(defaults.physical_width == 0 && defaults.physical_height == 0,
                "default physical size is zero") ||
        !expect(near(defaults.dpi_scale, 1.0f), "default dpi scale is 1") ||
        !expect(near(defaults.insets.left, 0.0f) && near(defaults.insets.top, 0.0f) &&
                    near(defaults.insets.right, 0.0f) && near(defaults.insets.bottom, 0.0f),
                "default insets are zero") ||
        !expect(defaults.focused, "default focused") ||
        !expect(!defaults.occluded, "default not occluded") ||
        !expect(!defaults.minimized, "default not minimized") ||
        // Display capabilities default to the documented fallbacks, each recorded as assumed
        // (ADR-023 rule 7), so a default snapshot never looks measured.
        !expect(defaults.display == tessera::hal::kNoDisplayId, "default display is unknown") ||
        !expect(near(defaults.refresh_hz, tessera::hal::kAssumedDisplayRefreshHz),
                "default refresh is the 60 Hz fallback") ||
        !expect(defaults.assumed.refresh_hz != 0 && defaults.assumed.vrr != 0 &&
                    defaults.assumed.work_area != 0 && defaults.assumed.orientation != 0,
                "every unmeasured capability is recorded as assumed") ||
        // The default window is opaque with no OS material (glass-v1.md section 6).
        !expect(defaults.backdrop == BackdropMaterial::NoMaterial, "default backdrop none") ||
        !expect(!defaults.transparent, "default opaque") ||
        !expect(!defaults.backdrop_fallback, "default no backdrop fallback")) {
        return 1;
    }

    WindowMetrics metrics;
    metrics.logical_width = 1280;
    metrics.logical_height = 720;
    metrics.physical_width = 2560;
    metrics.physical_height = 1440;
    metrics.dpi_scale = 2.0f;
    metrics.insets.left = 8.0f;
    metrics.insets.top = 16.0f;
    metrics.insets.right = 8.0f;
    metrics.insets.bottom = 24.0f;
    metrics.focused = false;
    metrics.occluded = true;
    metrics.minimized = false;
    metrics.backdrop = BackdropMaterial::Mica;
    metrics.transparent = true;
    metrics.backdrop_fallback = false;

    if (!expect(metrics.logical_width == 1280 && metrics.logical_height == 720,
                "logical size fields") ||
        !expect(metrics.physical_width == 2560 && metrics.physical_height == 1440,
                "physical size fields") ||
        !expect(near(metrics.dpi_scale, 2.0f), "dpi scale field") ||
        !expect(near(metrics.insets.left, 8.0f) && near(metrics.insets.top, 16.0f) &&
                    near(metrics.insets.right, 8.0f) && near(metrics.insets.bottom, 24.0f),
                "inset fields") ||
        !expect(!metrics.focused && metrics.occluded && !metrics.minimized, "lifecycle fields") ||
        !expect(metrics.backdrop == BackdropMaterial::Mica && metrics.transparent,
                "backdrop fields")) {
        return 2;
    }

    // The descriptor's startup request is a value, so an explicit `none`/opaque window is the
    // unchanged default (a project that never asks for glass pays nothing).
    const tessera::hal::WindowDesc default_desc;
    if (!expect(default_desc.backdrop == WindowBackdrop::Disabled, "default desc backdrop") ||
        !expect(!default_desc.transparent && !default_desc.win10_acrylic,
                "default desc transparency")) {
        return 6;
    }

    WindowEvent event;
    if (!expect(event.type == WindowEventType::Resize, "default event type") ||
        !expect(event.metrics.logical_width == 0, "default event metrics")) {
        return 3;
    }

    event.type = WindowEventType::DpiChange;
    event.metrics = metrics;
    if (!expect(event.type == WindowEventType::DpiChange, "event type is assignable") ||
        !expect(event.metrics.logical_width == 1280 && near(event.metrics.dpi_scale, 2.0f),
                "event carries metrics")) {
        return 4;
    }

    // The normalized taxonomy is distinct and ordered as documented.
    constexpr WindowEventType kAllTypes[] = {
        WindowEventType::Resize,
        WindowEventType::DpiChange,
        WindowEventType::Focus,
        WindowEventType::Blur,
        WindowEventType::Occluded,
        WindowEventType::Minimized,
        WindowEventType::Restored,
        WindowEventType::Close,
        WindowEventType::SystemSettingsChanged,
    };
    for (std::size_t i = 0; i < std::size(kAllTypes); ++i) {
        for (std::size_t j = i + 1; j < std::size(kAllTypes); ++j) {
            if (!expect(static_cast<int>(kAllTypes[i]) != static_cast<int>(kAllTypes[j]),
                        "event types are distinct")) {
                return 5;
            }
        }
    }

    tessera::testing::out() << "window_metrics: ok\n";
    return 0;
}
