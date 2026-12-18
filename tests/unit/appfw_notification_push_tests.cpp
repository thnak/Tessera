// SPDX-License-Identifier: MIT
//
// The push cases of the notification contract suite (docs/specs/notifications-v1.md section 6 and
// section 10; issue #452). Provider-neutral token registration, remote payload delivery through the
// same consent/validation path as `schedule`, and the bounded held-event queue, all against the
// in-memory fake back end: no OS, no provider account, no clock, no network.

#include "appfw_notification_support.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace notif_test::cases {

using appfw::NotificationStatus;

appfw::PushPayload make_payload(std::string message_id, std::string id = "",
                                std::uint64_t at_ms = 0) {
    appfw::PushPayload payload;
    payload.message_id = std::move(message_id);
    payload.notification = make_request(std::move(id), at_ms);
    return payload;
}

void token_registration_and_refresh() {
    NotifFixture f;
    std::vector<appfw::PushEvent> events;
    f.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { events.push_back(event); });

    // Registration displays nothing and never prompts, so it is not gated by consent.
    expect(f.service->register_push_token({"fcm", "tok-1"}) == NotificationStatus::Registered,
           "a token registers without a permission grant");
    appfw::PushEvent expected;
    expected.kind = appfw::PushEventKind::TokenRegistered;
    expected.provider = "fcm";
    expected.token = "tok-1";
    expect(events.size() == 1 && events[0] == expected,
           "the token reaches the push handler normalized");
    expect(f.backend.post_calls() == 0, "token registration is not a post");

    // Re-registering the same provider is a refresh: accepted, new token delivered, never an error.
    expect(f.service->register_push_token({"fcm", "tok-2"}) == NotificationStatus::Registered,
           "re-registering a provider refreshes it");
    expect(events.size() == 2 && events[1].provider == "fcm" && events[1].token == "tok-2",
           "the refreshed token is delivered");

    const std::size_t before_bad = events.size();
    expect(f.service->register_push_token({"", "tok"}) == NotificationStatus::InvalidRequest &&
               f.service->register_push_token({"fcm", ""}) == NotificationStatus::InvalidRequest,
           "an empty provider or token is InvalidRequest");
    std::string token(4096, 'a');
    expect(f.service->register_push_token({"apns", token}) == NotificationStatus::Registered &&
               events.size() == before_bad + 1,
           "a token at the 4096-byte bound is accepted");
    token.push_back('a');
    expect(f.service->register_push_token({"apns", token}) == NotificationStatus::InvalidRequest &&
               events.size() == before_bad + 1,
           "a token past the bound is refused without an event");

    f.backend.set_capabilities(capabilities_without_push());
    expect(f.service->register_push_token({"wns", "tok"}) == NotificationStatus::Unsupported,
           "a back end with no push capability is Unsupported");
    expect(events.size() == before_bad + 1, "an unsupported registration emits nothing");
    expect(appfw::notification_status_name(NotificationStatus::Registered) == "registered",
           "the Registered status has a stable name");
    expect(appfw::push_event_kind_name(appfw::PushEventKind::TokenRegistered) ==
                   "push-token-registered" &&
               appfw::push_event_kind_name(appfw::PushEventKind::PayloadDelivered) ==
                   "push-payload-delivered",
           "push event kind names are stable");
}

void held_push_events_are_bounded() {
    NotifFixture f(appfw::all_permissions_mask(), 2, 4, 2);
    expect(f.service->register_push_token({"fcm", "one"}) == NotificationStatus::Registered &&
               f.service->register_push_token({"fcm", "two"}) == NotificationStatus::Registered &&
               f.service->register_push_token({"fcm", "three"}) == NotificationStatus::Registered,
           "three tokens register before a handler exists");
    expect(f.service->held_events() == 2 && f.service->held_activations() == 0,
           "push events are held bounded FIFO and are not activations");

    std::vector<appfw::PushEvent> seen;
    f.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { seen.push_back(event); });
    expect(seen.size() == 2 && seen[0].token == "two" && seen[1].token == "three",
           "the oldest is dropped and the rest drain in order");
    expect(f.service->held_events() == 0, "the held queue is drained");

    expect(f.service->register_push_token({"apns", "live"}) == NotificationStatus::Registered &&
               seen.size() == 3 && seen[2].token == "live",
           "with a handler an event is delivered immediately");

    // A payload event is held too when no handler is installed.
    f.service->set_push_event_handler(nullptr);
    f.grant();
    const auto delivered = f.service->on_push_payload(make_payload("msg-held"));
    expect(delivered.status == NotificationStatus::Scheduled && f.service->held_events() == 1 &&
               f.service->held_activations() == 0,
           "a payload event is held without a handler, not treated as an activation");
    std::vector<appfw::PushEvent> drained;
    f.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { drained.push_back(event); });
    expect(drained.size() == 1 && drained[0].kind == appfw::PushEventKind::PayloadDelivered &&
               drained[0].message_id == "msg-held" && drained[0].notification.id == "msg-held",
           "the held payload event drains in order");

    // A zero bound drops events instead of unbounded growth.
    NotifFixture zero(appfw::all_permissions_mask(), 2, 4, 0);
    zero.grant();
    std::vector<appfw::PushEvent> none;
    expect(zero.service->register_push_token({"fcm", "dropped"}) ==
                   NotificationStatus::Registered &&
               zero.service->held_events() == 0,
           "a zero held bound drops token events");
    expect(zero.service->on_push_payload(make_payload("msg-zero")).ok() &&
               zero.service->held_events() == 0,
           "a zero held bound drops payload events");
    zero.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { none.push_back(event); });
    expect(none.empty(), "nothing is replayed after the zero bound dropped it");
}

void push_payload_delivery_and_events() {
    NotifFixture f;
    f.grant();
    std::vector<appfw::PushEvent> events;
    f.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { events.push_back(event); });

    // An empty notification id falls back to the message id as the deduplication id.
    const auto first = f.service->on_push_payload(make_payload("msg-1"));
    expect(first.status == NotificationStatus::Scheduled &&
               first.permission == appfw::PermissionState::Granted,
           "a granted app delivers a payload");
    expect(f.backend.shown().size() == 1 && f.backend.shown()[0].id == "msg-1",
           "the payload posts immediately with the message id as its deduplication id");
    appfw::PushEvent expected;
    expected.kind = appfw::PushEventKind::PayloadDelivered;
    expected.message_id = "msg-1";
    expected.notification = make_request("msg-1");
    expect(events.size() == 1 && events[0] == expected,
           "PushPayloadDelivered carries the message id and normalized request");

    const auto second = f.service->on_push_payload(make_payload("msg-2", "order-42"));
    expect(second.status == NotificationStatus::Scheduled && events.size() == 2 &&
               events[1].message_id == "msg-2" && events[1].notification.id == "order-42",
           "an explicit notification id is kept");

    auto replacement = make_payload("msg-3", "order-42");
    replacement.notification.body = "second";
    const auto replaced = f.service->on_push_payload(replacement);
    expect(replaced.status == NotificationStatus::Replaced && events.size() == 3 &&
               events[2].notification.body == "second" && f.backend.shown().size() == 2,
           "reusing a notification id replaces and still emits the event");

    auto armed = make_payload("msg-4", "", 5000);
    expect(f.service->on_push_payload(armed).status == NotificationStatus::Scheduled &&
               f.service->pending().size() == 1 && f.backend.armed().size() == 1 &&
               events.size() == 4,
           "a future payload arms and emits");
    armed.notification.deliver_at_ms = 6000;
    expect(f.service->on_push_payload(armed).status == NotificationStatus::Replaced &&
               f.service->pending().size() == 1 && f.backend.armed().size() == 1 &&
               events.size() == 5,
           "a repeated future payload replaces and emits");
}

void push_payload_requires_consent_and_validation() {
    NotifFixture f;
    std::vector<appfw::PushEvent> events;
    f.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { events.push_back(event); });
    const auto payload = make_payload("msg-1");
    const auto denied = f.service->on_push_payload(payload);
    expect(denied.status == NotificationStatus::PermissionNotGranted &&
               denied.permission == appfw::PermissionState::NotDetermined &&
               f.backend.post_calls() == 0 && events.empty(),
           "before any answer: a value, nothing posted, no event");

    NotifFixture undeclared(0);
    undeclared.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { events.push_back(event); });
    expect(undeclared.service->on_push_payload(payload).status ==
                   NotificationStatus::PermissionNotGranted &&
               undeclared.backend.post_calls() == 0 && events.empty(),
           "an undeclared permission refuses the payload without touching the back end");

    NotifFixture permanent;
    permanent.permissions.backend.push_permanently_denied();
    (void)permanent.permissions.ask(appfw::Permission::Notifications);
    const auto refused = permanent.service->on_push_payload(payload);
    expect(refused.status == NotificationStatus::PermissionNotGranted &&
               refused.permission == appfw::PermissionState::PermanentlyDenied,
           "a permanently denied permission is returned with its state");

    NotifFixture granted;
    granted.grant();
    granted.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { events.push_back(event); });
    const auto before = events.size();
    expect(granted.service->on_push_payload(make_payload("")).status ==
                   NotificationStatus::InvalidRequest &&
               granted.backend.post_calls() == 0 && events.size() == before,
           "an empty message id is invalid and emits nothing");
    auto bad_channel = make_payload("msg-2");
    bad_channel.notification.channel = "nope";
    expect(granted.service->on_push_payload(bad_channel).status ==
                   NotificationStatus::UnknownChannel &&
               granted.backend.post_calls() == 0 && events.size() == before,
           "an unknown channel is refused and emits nothing");
    auto empty_body = make_payload("msg-3", "n3");
    empty_body.notification.title.clear();
    empty_body.notification.body.clear();
    expect(granted.service->on_push_payload(empty_body).status ==
                   NotificationStatus::InvalidRequest &&
               granted.backend.post_calls() == 0 && events.size() == before,
           "an empty title and body is invalid and emits nothing");
}

void push_payload_capability_and_bounds() {
    NotifFixture f;
    f.grant();
    std::vector<appfw::PushEvent> events;
    f.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { events.push_back(event); });
    f.backend.set_capabilities(capabilities_without_push());
    expect(f.service->on_push_payload(make_payload("msg-1")).status ==
               NotificationStatus::Unsupported,
           "a back end with no push capability is Unsupported");
    expect(f.backend.post_calls() == 0 && events.empty(), "nothing was posted or emitted");

    NotifFixture bounded;
    bounded.grant();
    bounded.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { events.push_back(event); });
    expect(bounded.service->schedule(make_request("a", 100)).ok() &&
               bounded.service->schedule(make_request("b", 200)).ok(),
           "the armed bound is full");
    const std::size_t posts = bounded.backend.post_calls();
    expect(bounded.service->on_push_payload(make_payload("msg-bound", "", 500)).status ==
                   NotificationStatus::TooManyPending &&
               bounded.service->pending().size() == 2 && bounded.backend.post_calls() == posts &&
               events.empty(),
           "payload overflow is TooManyPending, posts nothing and emits nothing");

    NotifFixture refused;
    refused.grant();
    refused.service->set_push_event_handler(
        [&](const appfw::PushEvent& event) { events.push_back(event); });
    refused.backend.set_refuse_posts(true);
    expect(refused.service->on_push_payload(make_payload("msg-refused")).status ==
                   NotificationStatus::Unsupported &&
               refused.service->pending().empty() && refused.backend.shown().empty() &&
               events.empty(),
           "a back-end refusal emits nothing");
}

} // namespace notif_test::cases

namespace notif_test {

void run_push_cases() {
    cases::token_registration_and_refresh();
    cases::held_push_events_are_bounded();
    cases::push_payload_delivery_and_events();
    cases::push_payload_requires_consent_and_validation();
    cases::push_payload_capability_and_bounds();
}

} // namespace notif_test
