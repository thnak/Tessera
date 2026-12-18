// SPDX-License-Identifier: MIT
//
// The built-in services of a window's device group (ADR-104 follow-up 3, issue #1611): the group
// provides a `TimerHost` on its own clock and timer queue, anchored to the Unix epoch once, so a
// component that uses `useNow` or a timer effect mounts with `group.services()` (or a scope whose
// parent it is) and needs no timer wiring. With no timer armed the group schedules nothing, so the
// park is the idle clamp; an armed tick is the next wake. Runs on the null backend (no surface).

#include "tessera/app/idle_policy.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace {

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
        tessera::testing::out() << "app_window_services: skipped (no null device)\n";
        return 0;
    }
    const tessera::appfw::ServiceContext& services = group.services();
    expect(services.find<tessera::appfw::TimerHost>() == &group.timer_host(),
           "the group provides its TimerHost");
    expect(group.timer_host().platform() == group.platform(),
           "the TimerHost service is bound to the group's platform");
    expect(group.timer_host().epoch_offset_ms() != 0.0, "anchored to the Unix epoch at startup");

    // A child scope (the app's own services) resolves it through its parent.
    tessera::appfw::ServiceContext app_scope(4, &services);
    expect(app_scope.freeze().has_value(), "the app scope freezes");
    expect(app_scope.find<tessera::appfw::TimerHost>() == &group.timer_host(),
           "an app scope parented on the group resolves the host");

    // Idle: nothing armed, so the group parks for the clamp, not a timer.
    expect(group.next_wait_seconds() >= tessera::app::kMaxIdleWaitSeconds - 1e-9,
           "with no timer armed the group schedules no wake");
    tessera::appfw::TimerSlot slot;
    expect(group.timer_host().arm_interval(slot, 100.0, [] {}), "a tick arms");
    expect(group.next_wait_seconds() <= 0.1 + 1e-6, "the armed tick is the next wake");
    group.timer_host().disarm(slot);
    expect(group.next_wait_seconds() >= tessera::app::kMaxIdleWaitSeconds - 1e-9,
           "disarmed, the group idles again");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "app_window_services tests passed\n";
    return 0;
}
