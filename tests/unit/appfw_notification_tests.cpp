// SPDX-License-Identifier: MIT
//
// The local notification and activation cases of the contract suite (docs/specs/notifications-v1.md
// section 10; issue #452). Fake notification and permission back ends, a manual clock, a
// hand-drained completion queue and a route table: no OS, no wall clock, no network.
//
// The push cases live in `appfw_notification_push_tests.cpp`; both share
// `appfw_notification_support.hpp`.

#include "appfw_navigation_test_support.hpp"
#include "appfw_notification_support.hpp"

#include <string>
#include <vector>

namespace notif_test::cases {

using appfw::NotificationStatus;

void schedule_then_cancel() {
    NotifFixture f;
    f.grant();
    const auto scheduled = f.service->schedule(make_request("n1", 5000));
    expect(scheduled.status == NotificationStatus::Scheduled, "a granted app schedules");
    expect(f.backend.armed().size() == 1 && f.service->pending().size() == 1,
           "the notification is armed and tracked");
    expect(f.service->cancel("n1"), "cancel reports it removed one");
    expect(f.backend.armed().empty() && f.service->pending().empty(), "nothing remains armed");
    expect(!f.service->cancel("n1"), "cancelling again reports nothing removed");

    // Delivery by the OS drops it from the pending set and remembers the id for deduplication.
    expect(f.service->schedule(make_request("n2", 100)).ok(), "a second one schedules");
    expect(f.backend.fire("n2"), "the fake fires it");
    f.service->on_delivered("n2");
    expect(f.service->pending().empty() && f.backend.shown().size() == 1, "delivered, not pending");
    expect(f.service->schedule(make_request("n2")).status == NotificationStatus::Replaced,
           "a delivered id still replaces");
    expect(f.backend.shown().size() == 1, "the delivered notification was replaced in place");
}

void deduplication_and_validation() {
    NotifFixture f;
    f.grant();
    expect(f.service->schedule(make_request("n1", 100)).status == NotificationStatus::Scheduled,
           "first");
    auto again = make_request("n1", 200);
    again.body = "updated";
    expect(f.service->schedule(again).status == NotificationStatus::Replaced,
           "the same id replaces");
    expect(f.backend.armed().size() == 1 && f.backend.armed()[0].body == "updated",
           "one armed notification with the new body");

    auto bad_channel = make_request("n3");
    bad_channel.channel = "nope";
    expect(f.service->schedule(bad_channel).status == NotificationStatus::UnknownChannel,
           "an unconfigured channel is refused");
    expect(f.service->schedule(make_request("")).status == NotificationStatus::InvalidRequest,
           "an empty id is invalid");

    expect(f.service->schedule(make_request("n4", 300)).ok(), "second distinct pending");
    expect(f.service->schedule(make_request("n5", 400)).status ==
               NotificationStatus::TooManyPending,
           "the pending bound holds");
    expect(f.service->schedule(make_request("n6")).ok(), "an immediate one is not bounded");

    appfw::NotificationBackendCapabilities no_caps;
    no_caps.scheduling = false;
    no_caps.actions = false;
    no_caps.badge = false;
    no_caps.push = false;
    f.backend.set_capabilities(no_caps);
    expect(f.service->schedule(make_request("n7", 500)).status == NotificationStatus::Unsupported,
           "scheduling on a back end without it is Unsupported");
    expect(f.service->set_badge(3) == NotificationStatus::Unsupported,
           "so is a badge without badge support");

    appfw::NotificationBackendCapabilities no_actions;
    no_actions.actions = false;
    f.backend.set_capabilities(no_actions);
    auto action = make_request("n8", 600);
    action.actions.push_back({"reply", "Reply"});
    expect(f.service->schedule(action).status == NotificationStatus::Unsupported,
           "an action without actions capability is Unsupported");
}

void denied_permission_returns_a_value() {
    NotifFixture f;
    auto result = f.service->schedule(make_request("n1"));
    expect(result.status == NotificationStatus::PermissionNotGranted &&
               result.permission == appfw::PermissionState::NotDetermined,
           "before any answer: a value, nothing posted");
    expect(f.backend.post_calls() == 0, "the back end was never called");
    expect(f.service->schedule(appfw::NotificationRequest{}).status ==
               NotificationStatus::PermissionNotGranted,
           "consent is checked before the request arguments");

    f.permissions.backend.push_permanently_denied();
    (void)f.permissions.ask(appfw::Permission::Notifications);
    result = f.service->schedule(make_request("n1"));
    expect(result.status == NotificationStatus::PermissionNotGranted &&
               result.permission == appfw::PermissionState::PermanentlyDenied,
           "denied: the status carries the permission state");
    expect(f.service->set_badge(1) == NotificationStatus::PermissionNotGranted,
           "a badge needs consent too");
    expect(f.backend.post_calls() == 0 && f.backend.badge() == 0, "still nothing posted");

    NotifFixture undeclared(0);
    expect(undeclared.service->schedule(make_request("n1")).status ==
               NotificationStatus::PermissionNotGranted,
           "an undeclared permission is refused as a value");
    expect(undeclared.service->set_badge(1) == NotificationStatus::PermissionNotGranted,
           "and so is a badge for an undeclared permission");
}

void revocation_cancels_pending() {
    NotifFixture f;
    f.grant();
    expect(f.service->schedule(make_request("n1", 100)).ok(), "armed");
    expect(f.service->schedule(make_request("n2")).ok(), "shown");
    expect(f.service->sync_consent() == 0, "still granted: nothing cancelled");
    f.permissions.backend.set_state(appfw::Permission::Notifications,
                                    appfw::PermissionState::Denied);
    (void)f.permissions.service->refresh();
    expect(f.service->sync_consent() == 1, "revoked: the one armed notification is cancelled");
    expect(f.backend.armed().empty(), "and withdrawn from the platform");
    expect(f.backend.shown().empty() && f.service->pending().empty(),
           "the shown list is cleared through cancel_all");
}

void cold_tap_routes_to_a_deep_link() {
    NotifFixture f;
    nav_test::Harness harness;
    // The platform reports the tap before the app has a handler: the app was launched by it.
    f.service->on_activation({"n1", "", "myapp://orders/42", false});
    expect(f.service->held_activations() == 1, "the activation is held, not lost");

    std::vector<appfw::NotificationActivation> seen;
    f.service->set_activation_handler(
        [&](const appfw::NotificationActivation& a) { seen.push_back(a); });
    expect(seen.size() == 1 && seen[0].cold_start, "delivered once the handler exists, as cold");
    expect(f.service->held_activations() == 0, "the queue is drained");

    const auto routed = appfw::route_notification_activation(harness.table, harness.controller,
                                                             nav_test::link_config(), seen[0]);
    expect(routed.has_value() && routed->outcome == appfw::DeepLinkOutcome::Synthesized,
           "a cold tap synthesizes a stack");
    expect(harness.controller.depth() == 2 &&
               harness.controller.active()->route_id == "orders.detail",
           "root plus the target");
}

void hot_tap_routes_to_a_deep_link() {
    NotifFixture f;
    nav_test::Harness harness;
    expect(harness.controller.push("/settings").has_value(), "the settings route opens");
    std::vector<appfw::NotificationActivation> seen;
    f.service->set_activation_handler(
        [&](const appfw::NotificationActivation& a) { seen.push_back(a); });
    f.service->on_activation({"n1", "open", "myapp://orders/42", true});
    expect(seen.size() == 1 && !seen[0].cold_start && seen[0].action_id == "open",
           "a running app is hot, whatever the platform claimed");

    const auto routed = appfw::route_notification_activation(harness.table, harness.controller,
                                                             nav_test::link_config(), seen[0]);
    expect(routed.has_value() && routed->outcome == appfw::DeepLinkOutcome::Pushed,
           "a hot tap pushes");
    expect(harness.controller.depth() == 2, "onto the existing stack");

    const auto hostile = appfw::route_notification_activation(harness.table, harness.controller,
                                                              nav_test::link_config(),
                                                              {"n2", "", "evil://orders/1", false});
    expect(!hostile.has_value(), "a link outside the allowlist is refused, as a value");
    const auto empty = appfw::route_notification_activation(
        harness.table, harness.controller, nav_test::link_config(), {"n3", "", "", false});
    expect(!empty.has_value(), "no link is a value too");
}

void held_activations_are_bounded() {
    NotifFixture f;
    for (int i = 0; i < 6; ++i) {
        f.service->on_activation({"n" + std::to_string(i), "", "", false});
    }
    expect(f.service->held_activations() == 4, "the oldest are dropped past the bound");
}

void fake_delivery_paths() {
    NotifFixture f;
    f.grant();
    // An immediate notification is shown at once and is never tracked as pending.
    expect(f.service->schedule(make_request("now")).ok(), "immediate posts");
    expect(f.backend.shown().size() == 1 && f.service->pending().empty(), "shown, not pending");
    // Re-posting a shown id replaces it rather than duplicating it.
    auto updated = make_request("now");
    updated.body = "newer";
    expect(f.service->schedule(updated).status == NotificationStatus::Replaced, "re-post replaces");
    expect(f.backend.shown().size() == 1 && f.backend.shown()[0].body == "newer",
           "a shown id is replaced in place");
    expect(f.service->cancel("now") && f.backend.shown().empty(),
           "cancel removes a shown notification");

    // A platform refusal surfaces as a value and leaves no pending state behind.
    f.backend.set_refuse_posts(true);
    const auto refused = f.service->schedule(make_request("later", 900));
    expect(refused.status == NotificationStatus::Unsupported && f.service->pending().empty(),
           "a refused post is Unsupported and not tracked");
    f.backend.set_refuse_posts(false);

    // Firing is by id only; an unknown id reports false and changes nothing.
    expect(f.service->schedule(make_request("a", 100)).ok() &&
               f.service->schedule(make_request("b", 200)).ok(),
           "two armed");
    expect(!f.backend.fire("missing") && f.backend.armed().size() == 2, "unknown id is a no-op");
    expect(f.backend.fire("b") && f.backend.armed().size() == 1, "fire moves one to shown");

    expect(f.service->set_badge(7) == NotificationStatus::Scheduled && f.backend.badge() == 7,
           "a badge reaches the back end");
    expect(f.service->set_badge(0) == NotificationStatus::Scheduled && f.backend.badge() == 0,
           "zero clears the badge");
    f.service->cancel_all();
    expect(f.backend.armed().empty() && f.backend.shown().empty() && f.service->pending().empty(),
           "cancel_all clears armed, shown and pending");
}

} // namespace notif_test::cases

namespace notif_test {

void run_local_cases() {
    cases::fake_delivery_paths();
    cases::schedule_then_cancel();
    cases::deduplication_and_validation();
    cases::denied_permission_returns_a_value();
    cases::revocation_cancels_pending();
    cases::cold_tap_routes_to_a_deep_link();
    cases::hot_tap_routes_to_a_deep_link();
    cases::held_activations_are_bounded();
}

} // namespace notif_test
