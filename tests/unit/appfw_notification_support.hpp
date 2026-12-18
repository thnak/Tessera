// SPDX-License-Identifier: MIT
//
// Shared fixture of the notification contract suite (issue #452,
// docs/specs/notifications-v1.md section 10). Header-only: the suite is split across
// `appfw_notification_tests.cpp` (local notifications and activation) and
// `appfw_notification_push_tests.cpp` (push token registration, payload delivery and normalized
// push events) because each TU has to stay inside the file-size budget, and the fixture is
// identical. No OS, no wall clock, no network.

#pragma once

#include "permissions_test_support.hpp"
#include "tessera/appfw/notification_fake.hpp"
#include "tessera/appfw/notification_service.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace notif_test {

namespace appfw = tessera::appfw;

// The failure count of the test binary. Inline, so every TU shares one counter and one exit code.
inline int failures = 0;

inline bool expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
    return condition;
}

// The whole deterministic stack for one case: the permission fixture (manual clock, completion
// queue, permission service) plus the in-memory notification back end and the service over them.
struct NotifFixture {
    explicit NotifFixture(std::uint64_t declared = appfw::all_permissions_mask(),
                          std::size_t max_pending = 2, std::size_t max_held_activations = 4,
                          std::size_t max_held_events = 16)
        : permissions(declared) {
        appfw::NotificationConfig config;
        config.channels = {{"orders", "Orders", false}, {"promo", "Promotions", true}};
        config.max_pending = max_pending;
        config.max_held_activations = max_held_activations;
        config.max_held_events = max_held_events;
        service =
            std::make_unique<appfw::NotificationService>(config, backend, *permissions.service);
    }

    void grant() {
        permissions.backend.push_outcome(appfw::PermissionState::Granted);
        (void)permissions.ask(appfw::Permission::Notifications);
    }

    permissions_test::Fixture permissions;
    appfw::FakeNotificationBackend backend;
    std::unique_ptr<appfw::NotificationService> service;
};

// The notification back end with push switched off (Linux desktop, unpackaged Windows without
// WNS, or any back end with no provider; spec section 7).
inline appfw::NotificationBackendCapabilities capabilities_without_push() {
    appfw::NotificationBackendCapabilities caps;
    caps.push = false;
    return caps;
}

inline appfw::NotificationRequest make_request(std::string id, std::uint64_t at_ms = 0) {
    appfw::NotificationRequest request;
    request.id = std::move(id);
    request.channel = "orders";
    request.title = "Order shipped";
    request.body = "Order 42 is on its way";
    request.deliver_at_ms = at_ms;
    request.link = "myapp://orders/42";
    return request;
}

} // namespace notif_test
