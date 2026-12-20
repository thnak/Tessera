// SPDX-License-Identifier: MIT
//
// Window-level UI-thread watchdog wiring (issue #1859): the threshold on WindowOptions /
// WindowDeviceOptions reaches the group watchdog, and a direct group pump brackets itself as one
// UI tick. Null backend so no GPU or display is needed.

#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/diagnostics/ui_thread_watchdog.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cmath>
#include <cstdint>

namespace {

using tessera::app::WindowDevice;
using tessera::app::WindowDeviceOptions;
using tessera::app::WindowOptions;
using tessera::diagnostics::UiThreadWatchdog;
using tessera::rendering::rhi::Backend;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_watchdog: " << message << "\n";
    }
    return condition;
}

bool near(double actual, double expected) {
    return std::fabs(actual - expected) <= 1.0e-9;
}

} // namespace

int main() {
    bool ok = expect(near(WindowOptions{}.ui_stall_threshold_seconds, 0.5),
                     "WindowOptions defaults the watchdog threshold to 0.5 s") &&
              expect(near(WindowDeviceOptions{}.ui_stall_threshold_seconds, 0.5),
                     "WindowDeviceOptions defaults the watchdog threshold to 0.5 s");

    WindowDeviceOptions options;
    options.backend = Backend::Null;
    options.network_images = false;
    options.ui_stall_threshold_seconds = 0.25;
    WindowDevice group(options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_watchdog: skipped (no null device)\n";
        return ok ? 0 : 1;
    }
    UiThreadWatchdog* const watchdog = group.ui_thread_watchdog();
    ok = expect(watchdog != nullptr, "the group exposes its UI-thread watchdog") &&
         expect(watchdog != nullptr && near(watchdog->config().stall_threshold_seconds, 0.25),
                "the device option reaches the watchdog threshold") &&
         ok;
    if (watchdog == nullptr) {
        return 1;
    }

    const std::uint64_t before = watchdog->stats().beats;
    (void)group.pump_windows_once();
    ok = expect(watchdog->stats().beats == before + 1,
                "a direct group pump counts as one UI tick without double beats") &&
         ok;
    (void)group.pump_windows_once();
    ok =
        expect(watchdog->stats().beats == before + 2, "each direct group pump adds one beat") && ok;

    if (!ok) {
        tessera::testing::err() << "app_window_watchdog: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "app_window_watchdog: ok\n";
    return 0;
}
