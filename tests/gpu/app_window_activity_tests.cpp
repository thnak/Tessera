// SPDX-License-Identifier: MIT
//
// The group's activity guard shortens the driver park (appfw-vs-gpui section 9 item 4): while
// an `ActivityGuard` is held against the group's registry, `WindowDevice::next_wait_seconds()`
// drops from the full idle clamp to the activity poll, and releasing the guard restores the
// clamp. This is the driver-level twin of the pure join in `app_idle_tests`/`app_activity_tests`:
// the per-window park in `window_run.cpp` joins the same predicate, and this test proves the
// group park (the tray/window-less loop) reads the live registry. Runs on the null backend (no
// surface); skipped when no null device exists.

#include "tessera/app/activity_guard.hpp"
#include "tessera/app/idle_policy.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace {

using tessera::app::ActivityGuard;
using tessera::app::WindowDevice;
using tessera::app::WindowDeviceOptions;

int failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    WindowDeviceOptions options;
    options.backend = tessera::rendering::rhi::Backend::Null;
    WindowDevice group(options);
    if (!group.available()) {
        tessera::testing::out() << "app_window_activity: skipped (no null device)\n";
        return 0;
    }

    // No hold: the group parks for the full idle clamp (nothing scheduled).
    expect(!group.activity_registry().has_active(), "no activity held at start");
    expect(group.next_wait_seconds() >= tessera::app::kMaxIdleWaitSeconds - 1e-9,
           "with nothing held the group parks for the idle clamp");

    // Hold a guard: the park drops to the activity poll while it is live.
    {
        ActivityGuard guard = group.activity_registry().acquire("capture");
        expect(guard.active() && group.activity_registry().has_active(),
               "the held guard marks the group active");
        const double wait = group.next_wait_seconds();
        expect(wait > 0.0 && wait <= tessera::app::kActivityPollSeconds + 1e-9,
               "while a guard is held the group park is the activity poll, not the clamp");
    }

    // Released: the clamp is back on the next query (no latch, no hysteresis).
    expect(!group.activity_registry().has_active(), "the registry is empty after release");
    expect(group.next_wait_seconds() >= tessera::app::kMaxIdleWaitSeconds - 1e-9,
           "after release the group parks for the idle clamp again");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "app_window_activity tests passed\n";
    return 0;
}
