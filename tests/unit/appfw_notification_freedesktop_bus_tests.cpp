// SPDX-License-Identifier: MIT
//
// Issue #1036 evidence, Linux only: the notification back end over the real UNIX-socket transport
// against a real `dbus-daemon`. A bare session bus has no notification server, so this pins the
// handshake, the match rules and the "no server" refusal end to end. Skips (77) without a bus or
// where a server is present.

#include "tessera/appfw/notification_freedesktop.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdlib>

int main() {
    using namespace tessera::appfw;
    const char* address = std::getenv("DBUS_SESSION_BUS_ADDRESS");
    if (address == nullptr || *address == '\0') {
        tessera::testing::out() << "appfw_notification_freedesktop_bus: skipped, no session bus\n";
        return 77;
    }
    FreedesktopNotificationConfig config;
    config.app_name = "tessera-1036";
    config.start_worker = false;
    FreedesktopNotificationBackend backend(std::move(config));
    backend.step(0);
    NotificationRequest request;
    request.id = "probe";
    request.title = "probe";
    if (backend.post(request)) {
        // A desktop owns the name here; do not show a notification from a test.
        (void)backend.cancel(request.id);
        tessera::testing::out()
            << "appfw_notification_freedesktop_bus: a server is present, skipped\n";
        return 77;
    }
    if (backend.failed_posts() != 0) {
        tessera::testing::err() << "appfw_notification_freedesktop_bus: unexpected failure\n";
        return 1;
    }
    tessera::testing::out() << "appfw_notification_freedesktop_bus: ok\n";
    return 0;
}
