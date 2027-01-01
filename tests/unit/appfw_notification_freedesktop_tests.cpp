// SPDX-License-Identifier: MIT
//
// The freedesktop notification back end against a scripted server (issue #1036): the calls it
// makes, replacement and closing, taps, provenance, server capabilities and absence, bounds. Only
// the last case starts the worker thread.

#include "notification_server_fake.hpp"
#include "tessera/appfw/notification_freedesktop.hpp"
#include "tessera/testing/err_stream.hpp"

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace tessera::appfw;
using notify_test::FakeNotificationServer;
using notify_test::ServerState;

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        tessera::testing::err() << "appfw_notification_freedesktop: " << what << "\n";
        ++failures;
    }
}

FreedesktopNotificationConfig config_for(ServerState& state) {
    FreedesktopNotificationConfig config;
    config.app_name = "Demo";
    config.channels = {{"chat", "Chat", false}, {"quiet", "Quiet", true}};
    config.environment.session_bus_address = "unix:path=/nonexistent";
    config.transport_factory = [&state] { return std::make_unique<FakeNotificationServer>(state); };
    config.start_worker = false;
    config.call_polls = 3;
    return config;
}

NotificationRequest request(const std::string& id) {
    NotificationRequest r;
    r.id = id;
    r.channel = "chat";
    r.title = "Title " + id;
    r.body = "a < b & c";
    r.link = "app://open/" + id;
    r.actions = {{"reply", "Reply"}};
    return r;
}

std::vector<NotificationActivation> taps(FreedesktopNotificationBackend& backend) {
    std::vector<NotificationActivation> out;
    backend.step(0);
    (void)backend.drain([&](NotificationActivation a) { out.push_back(std::move(a)); });
    return out;
}

void posts_replaces_and_closes() {
    ServerState state;
    FreedesktopNotificationBackend backend(config_for(state));
    check(backend.post(request("a")), "post queues");
    check(state.notified.empty(), "post sends nothing on the caller");
    backend.step(0);
    check(state.matches.size() == 2, "two match rules");
    check(state.notified.size() == 1, "one Notify");
    if (state.notified.size() != 1) {
        return;
    }
    const auto& sent = state.notified[0];
    check(sent.app_name == "Demo" && sent.summary == "Title a", "name and summary");
    check(sent.body == "a < b & c", "no markup escaping without body-markup");
    check(sent.actions == std::vector<std::string>{"default", "Open", "reply", "Reply"}, "actions");
    check(sent.hints.empty(), "no hints on a loud channel");
    auto again = request("a");
    again.channel = "quiet";
    check(backend.post(again), "replace queues");
    backend.step(0);
    check(state.notified.size() == 2 && state.notified[1].replaces == 41, "replaces_id");
    check(state.notified.size() == 2 &&
              state.notified[1].hints == std::vector<std::string>{"suppress-sound"},
          "silent channel hint");
    check(backend.cancel("a"), "cancel a shown one");
    check(!backend.cancel("a"), "cancel twice");
    backend.step(0);
    check(state.closed == std::vector<std::uint32_t>{41}, "CloseNotification");
    (void)backend.post(request("b"));
    (void)backend.post(request("c"));
    backend.step(0);
    backend.cancel_all();
    backend.step(0);
    check(state.closed.size() == 3, "cancel_all closes each");
    // Cancelled before it was sent: nothing reaches the server.
    (void)backend.post(request("d"));
    check(backend.cancel("d"), "cancel a queued one");
    backend.step(0);
    check(state.notified.size() == 4, "the cancelled post is never sent");
    check(backend.failed_posts() == 0, "nothing failed");
}

void taps_are_normalized_and_authenticated() {
    ServerState state;
    int wakes = 0;
    auto config = config_for(state);
    config.wake = [&wakes] { ++wakes; };
    FreedesktopNotificationBackend backend(std::move(config));
    (void)backend.post(request("a"));
    backend.step(0);

    state.action_invoked(41, "default", ":1.66");
    check(taps(backend).empty(), "a forged sender is ignored");
    state.action_invoked(99, "default");
    check(taps(backend).empty(), "an unknown id is ignored");
    state.action_invoked(41, "delete-everything");
    check(taps(backend).empty(), "an unoffered key is ignored");

    state.action_invoked(41, "default");
    auto got = taps(backend);
    check(got.size() == 1 && got[0].notification_id == "a" && got[0].action_id.empty() &&
              got[0].link == "app://open/a",
          "body tap");
    state.action_invoked(41, "reply");
    state.notification_closed(41);
    got = taps(backend);
    check(got.size() == 1 && got[0].action_id == "reply", "action tap before close");
    check(wakes == 2, "one wake per tap");
    state.action_invoked(41, "default");
    check(taps(backend).empty(), "nothing after close");
    check(!backend.cancel("a"), "a closed one is forgotten");
}

void honors_server_capabilities() {
    ServerState state;
    state.capabilities = {"body-markup"};
    FreedesktopNotificationBackend backend(config_for(state));
    auto r = request("a");
    // Over the codec's string bound, with an invalid byte, a NUL and a character on the cut.
    r.title = std::string("x\0\xff", 3) + std::string(508, 'y') + "\xe2\x82\xac";
    check(backend.post(r), "post");
    backend.step(0);
    check(state.notified.size() == 1, "sent");
    if (state.notified.size() != 1) {
        return;
    }
    check(state.notified[0].actions.empty(), "no actions without the capability");
    check(state.notified[0].body == "a &lt; b &amp; c", "markup escaped");
    check(state.notified[0].summary == "x??" + std::string(508, 'y'), "sanitized and cut");
    check(!backend.capabilities().scheduling && !backend.capabilities().push &&
              !backend.capabilities().badge,
          "capabilities");
    auto later = request("b");
    later.deliver_at_ms = 5;
    check(!backend.post(later), "no scheduling");
    check(!backend.set_badge(1), "no badge");
}

void no_server_or_no_bus() {
    ServerState state;
    state.server_present = false;
    FreedesktopNotificationBackend backend(config_for(state));
    backend.step(0);
    check(!backend.post(request("a")), "no server refuses");
    state.owner_changed(":1.9");
    backend.step(0);
    check(backend.post(request("a")), "a server that appears is used");
    backend.step(0);
    check(state.notified.size() == 1, "sent to the new server");
    state.owner_changed("");
    backend.step(0);
    check(!backend.post(request("b")), "the server left");
    check(!backend.cancel("a"), "its notifications are forgotten");

    ServerState dead;
    dead.refuse_connect = true;
    FreedesktopNotificationBackend none(config_for(dead));
    check(none.post(request("a")), "unknown until tried");
    none.step(0);
    check(none.failed_posts() == 1, "the queued post failed");
    check(!none.post(request("a")), "no bus refuses");
}

void silence_and_bounds() {
    ServerState state;
    auto config = config_for(state);
    config.max_queued = 2;
    FreedesktopNotificationBackend backend(std::move(config));
    backend.step(0);
    state.silent = true;
    check(backend.post(request("a")) && backend.post(request("b")), "two queue");
    check(!backend.post(request("c")), "the queue is bounded");
    backend.step(0);
    check(backend.failed_posts() == 2, "a silent server ends in a bounded failure");
}

// The worker sends, and a tap wakes the owner; destruction joins it.
void worker_delivers() {
    ServerState state;
    state.blocking = true;
    std::mutex mutex;
    std::condition_variable woken;
    int wakes = 0;
    auto config = config_for(state);
    config.start_worker = true;
    config.call_polls = 200;
    config.wake = [&] {
        const std::lock_guard lock(mutex);
        ++wakes;
        woken.notify_all();
    };
    FreedesktopNotificationBackend backend(std::move(config));
    check(backend.post(request("a")), "post");
    // A generous bound only so a hang fails instead of stalling the lane.
    const auto bound = std::chrono::seconds(30);
    {
        std::unique_lock lock(state.mutex);
        check(state.changed.wait_for(lock, bound, [&] { return !state.notified.empty(); }),
              "the worker sends");
    }
    // The reply is queued by now, so it is read before this signal.
    state.action_invoked(41, "default");
    {
        std::unique_lock lock(mutex);
        check(woken.wait_for(lock, bound, [&] { return wakes > 0; }), "the tap wakes");
    }
    std::size_t delivered = backend.drain([](const NotificationActivation&) {});
    check(delivered == 1, "drained");
}

} // namespace

int main() {
    posts_replaces_and_closes();
    taps_are_normalized_and_authenticated();
    honors_server_capabilities();
    no_server_or_no_bus();
    silence_and_bounds();
    worker_delivers();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "appfw_notification_freedesktop: ok\n";
    return 0;
}
