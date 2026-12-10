// SPDX-License-Identifier: MIT
//
// LiveService (ADR-112): connection state, topics as observables, backoff, polling fallback,
// invalidation to query refresh, watchdog and teardown. All against FakeLiveTransport.

#include "appfw_live_support.hpp"

namespace live_test {
namespace {

using appfw::LiveStatus;
using appfw::QueryMatcher;

constexpr const char* kOrders = R"({"topic":"orders","data":{"id":1}})";

QueryMatcher items_matcher() {
    return QueryMatcher{"items", "tenant-1", ""};
}

void connects_and_reports_status() {
    Live live;
    expect(live.status() == LiveStatus::Idle, "idle before start");
    live.service.start();
    live.flush();
    expect(live.status() == LiveStatus::Connecting, "connecting after start");
    expect(live.transport.connecting() &&
               live.transport.last_endpoint().url == "wss://live.example/hub",
           "the configured endpoint is used");
    live.transport.open();
    live.flush();
    expect(live.status() == LiveStatus::Connected, "an envelope connection is usable at once");
    expect(live.stack.harness.timers.size() == 0, "a connected static session holds no timer");
    expect(std::string(appfw::live_status_name(live.status())) == "connected", "status name");
}

void topics_are_observables() {
    Live live;
    auto first = live.service.subscribe("orders");
    expect(first.has_value(), "a topic subscribes before the connection exists");
    live.connect();
    expect(live.transport.sent().size() == 1 &&
               live.transport.sent()[0] == R"({"op":"subscribe","topic":"orders"})",
           "a pending topic is sent when the connection opens");

    auto again = live.service.subscribe("orders");
    expect(again.has_value() && *again == *first, "one topic is one observable");
    expect(live.transport.sent().size() == 1, "a second reference sends nothing");

    live.transport.frame(kOrders);
    live.transport.frame(R"({"topic":"orders","data":{"id":2}})");
    live.transport.frame(R"({"topic":"nobody","data":1})");
    live.flush();
    const auto& message = (*first)->get();
    expect(message.sequence == 2 && message.payload == R"({"id":2})",
           "the observable carries the latest message and a count");
    expect(live.service.stats().messages == 2, "a message for an unknown topic is not counted");

    expect(live.service.unsubscribe("orders") && live.transport.sent().size() == 1,
           "releasing one of two references keeps the topic");
    expect(live.service.unsubscribe("orders") && live.transport.sent().size() == 2 &&
               live.transport.sent()[1] == R"({"op":"unsubscribe","topic":"orders"})",
           "the last release unsubscribes on the wire");
    expect(!live.service.unsubscribe("orders"), "releasing an unknown topic is false");
    expect(!live.service.subscribe("").has_value(), "an empty topic is an error value");
}

void signalr_handshake_gates_the_connection() {
    Live live(appfw::make_signalr_json_codec());
    (void)live.service.subscribe("price");
    live.service.start();
    live.transport.open();
    live.flush();
    expect(live.status() == LiveStatus::Connecting, "still connecting until the handshake reply");
    expect(live.transport.sent().size() == 1 &&
               live.transport.sent()[0] == rs(R"({"protocol":"json","version":1})"),
           "the handshake is the first frame and nothing else is sent yet");
    live.transport.frame(rs("{}"));
    live.flush();
    expect(live.status() == LiveStatus::Connected, "connected after the reply");
    expect(live.transport.sent().size() == 2 &&
               live.transport.sent()[1] ==
                   rs(R"({"type":1,"target":"Subscribe","arguments":["price"]})"),
           "topics are subscribed after the handshake");
    live.transport.frame(rs(R"({"type":1,"target":"price","arguments":[42]})") +
                         rs(R"({"type":6})"));
    live.flush();
    expect(live.transport.sent().back() == rs(R"({"type":6})"), "a ping is answered");
    expect(live.service.stats().messages == 1, "the invocation was delivered as a message");
}

void handshake_error_and_server_close_reconnect() {
    Live live(appfw::make_signalr_json_codec());
    live.service.start();
    live.transport.open();
    live.transport.frame(rs(R"({"error":"bad"})"));
    live.flush();
    expect(live.status() == LiveStatus::Reconnecting && live.transport.closes() == 1,
           "a refused handshake closes and retries");
    live.advance(0.5);
    expect(live.transport.connects() == 2, "the retry happens after the first backoff");

    Live env;
    env.connect();
    env.transport.frame(R"({"op":"close","reason":"maintenance"})");
    env.flush();
    expect(env.status() == LiveStatus::Reconnecting, "a server close reconnects");
}

void backoff_grows_caps_and_resets() {
    appfw::LiveConfig config = default_config();
    config.polling_after_failures = 0; // backoff alone
    config.reconnect_max_seconds = 3.0;
    Live live(appfw::make_envelope_codec(), config);
    live.connect();
    live.transport.drop();
    live.flush();
    expect(live.status() == LiveStatus::Reconnecting, "a drop is reconnecting");
    expect(live.service.next_reconnect_delay_seconds() == 0.5, "first delay");
    live.advance(0.49);
    expect(live.transport.connects() == 1, "no attempt before the delay");
    live.advance(0.02);
    expect(live.transport.connects() == 2, "attempt after 0.5 s");
    live.transport.drop();
    expect(live.service.next_reconnect_delay_seconds() == 1.0, "a failed attempt doubles");
    live.advance(1.0);
    live.transport.drop();
    expect(live.service.next_reconnect_delay_seconds() == 2.0, "doubles again");
    live.advance(2.0);
    live.transport.drop();
    expect(live.service.next_reconnect_delay_seconds() == 3.0, "capped at the maximum");
    expect(live.status() == LiveStatus::Reconnecting, "never polling when the fallback is off");

    live.advance(3.0);
    live.transport.open();
    live.flush();
    expect(live.status() == LiveStatus::Connected, "connected again");
    live.transport.drop();
    expect(live.service.next_reconnect_delay_seconds() == 0.5,
           "a connection that worked restarts the schedule");
}

void jitter_uses_the_injected_source_only() {
    appfw::LiveConfig config = default_config();
    config.jitter_fraction = 0.5;
    config.random01 = [] { return 1.0; };
    Live live(appfw::make_envelope_codec(), config);
    live.connect();
    live.transport.drop();
    live.advance(0.24);
    expect(live.transport.connects() == 1, "jitter shortens the delay to 0.25 s");
    live.advance(0.02);
    expect(live.transport.connects() == 2, "attempt at the jittered deadline");
}

void polling_fallback_refreshes_queries_until_reconnected() {
    int polled = 0;
    appfw::LiveConfig config = default_config();
    config.polling_after_failures = 2;
    config.poll_interval_seconds = 10.0;
    config.on_poll = [&polled] { ++polled; };
    Live live(appfw::make_envelope_codec(), config);
    for (int i = 0; i < 5; ++i) {
        data_test::ok(live.stack, "1:a");
    }
    auto id = live.stack.client.add(data_test::list_spec());
    live.stack.client.activate(*id);
    data_test::pump(live.stack);
    expect(data_test::requests(live.stack) == 1, "the query loaded once");
    expect(live.service.invalidate_on("orders", items_matcher()).has_value(),
           "a valid matcher is accepted");

    live.connect();
    live.transport.refuse_next(2);
    live.transport.drop();
    live.advance(0.5);
    expect(live.status() == LiveStatus::Polling, "the second consecutive failure starts polling");
    expect(polled == 1 && data_test::requests(live.stack) == 2,
           "entering polling refreshes the mapped query once, now");

    live.advance(1.0);
    expect(live.transport.connects() == 3, "reconnect attempts continue while polling");
    live.advance(2.0);
    expect(live.transport.connecting(), "the third attempt got through");
    live.transport.open();
    live.flush();
    data_test::pump(live.stack);
    expect(live.status() == LiveStatus::Connected, "connected ends the fallback");
    expect(live.service.stats().resyncs == 1 && data_test::requests(live.stack) == 3,
           "a reconnect re-invalidates the mapped queries once");

    const auto polls = live.service.stats().polls;
    live.advance(60.0);
    expect(live.service.stats().polls == polls && polled == 1, "polling stopped");
}

void polling_repeats_on_the_interval() {
    appfw::LiveConfig config = default_config();
    config.polling_after_failures = 1;
    config.poll_interval_seconds = 10.0;
    Live live(appfw::make_envelope_codec(), config);
    live.transport.refuse_next(1000);
    live.service.start();
    expect(live.status() == LiveStatus::Polling && live.service.stats().polls == 1,
           "a refused first connect polls at once");
    live.advance(10.0);
    live.advance(10.0);
    expect(live.service.stats().polls >= 3, "one poll per interval");
    live.service.stop();
    expect(live.stack.harness.timers.size() == 0, "stop cancels reconnect and poll timers");
}

void polling_reason_tells_never_connected_from_dropped() {
    {
        appfw::LiveConfig config = default_config();
        config.polling_after_failures = 2;
        Live live(appfw::make_envelope_codec(), config);
        expect(live.service.polling_reason() == appfw::LivePollingReason::None, "none while idle");
        live.service.start();
        live.transport.drop(); // the attempt ends without opening
        live.advance(0.5);
        live.transport.drop();
        live.flush();
        expect(live.status() == LiveStatus::Polling, "two failed attempts poll");
        expect(live.service.polling_reason() == appfw::LivePollingReason::NeverConnected,
               "a server that never accepted is never_connected");
        live.advance(30.0);
        live.transport.open();
        live.flush();
        expect(live.status() == LiveStatus::Connected &&
                   live.service.polling_reason() == appfw::LivePollingReason::None,
               "a connection ends the polling reason");
    }
    {
        appfw::LiveConfig config = default_config();
        config.polling_after_failures = 1;
        Live live(appfw::make_envelope_codec(), config);
        live.connect();
        live.transport.drop();
        live.flush();
        expect(live.status() == LiveStatus::Polling &&
                   live.service.polling_reason() == appfw::LivePollingReason::Dropped,
               "a connection that worked and was lost is dropped");
        expect(std::string(appfw::live_polling_reason_name(live.service.polling_reason())) ==
                   "dropped",
               "the name is a stable string");
        live.service.stop();
        expect(live.service.polling_reason() == appfw::LivePollingReason::None,
               "stopped is not polling");
    }
}

void messages_invalidate_queries() {
    Live live;
    for (int i = 0; i < 4; ++i) {
        data_test::ok(live.stack, "1:a");
    }
    auto id = live.stack.client.add(data_test::list_spec());
    live.stack.client.activate(*id);
    data_test::pump(live.stack);
    expect(!live.service.invalidate_on("orders", QueryMatcher{"items", "", ""}).has_value(),
           "a matcher without a scope is an error value");
    expect(!live.service.invalidate_on("", items_matcher()).has_value(),
           "an empty topic is refused");
    expect(live.service.invalidate_on("orders", items_matcher()).has_value(), "valid mapping");
    live.connect();
    expect(live.transport.sent().size() == 1, "a mapped topic is subscribed with no observer");

    live.transport.frame(kOrders);
    data_test::pump(live.stack);
    expect(data_test::requests(live.stack) == 2, "a message refetches the observed query");
    live.transport.frame(R"({"topic":"other","data":1})");
    data_test::pump(live.stack);
    expect(data_test::requests(live.stack) == 2, "an unmapped topic refetches nothing");
    live.transport.frame(kOrders);
    live.transport.frame(kOrders);
    data_test::pump(live.stack);
    expect(live.service.stats().invalidations == 3, "every message invalidates, uncoalesced");
}

void watchdog_drops_a_silent_connection() {
    appfw::LiveConfig config = default_config();
    config.server_timeout_seconds = 10.0;
    Live live(appfw::make_envelope_codec(), config);
    live.connect();
    live.advance(5.0);
    live.transport.frame(R"({"op":"ping"})");
    live.advance(5.0);
    expect(live.status() == LiveStatus::Connected, "a frame within the window keeps it alive");
    live.advance(5.0);
    expect(live.status() == LiveStatus::Reconnecting && live.service.stats().watchdog_drops == 1,
           "ten silent seconds drop the connection");
    expect(live.transport.closes() == 1, "the dead transport was closed");
}

void malformed_frames_are_counted_not_fatal() {
    Live live;
    live.connect();
    live.transport.frame("garbage");
    live.flush();
    expect(live.service.stats().malformed == 1 && live.status() == LiveStatus::Connected,
           "a malformed frame is counted and ignored");
}

void stop_and_restart() {
    Live live;
    live.connect();
    live.service.stop();
    live.flush();
    expect(live.status() == LiveStatus::Closed && live.transport.closes() == 1, "stop closes");
    expect(live.stack.harness.timers.size() == 0, "no timer survives stop");
    expect(!live.transport.drop(), "a stopped service owns no connection");
    live.service.start();
    expect(live.status() == LiveStatus::Connecting && live.transport.connects() == 2,
           "start after stop begins a fresh connection");
}

void destruction_cancels_timers() {
    data_test::Stack stack;
    ui::UpdateScheduler scheduler;
    appfw::FakeLiveTransport transport;
    {
        appfw::LiveService service(transport, appfw::make_envelope_codec(), stack.harness.clock,
                                   stack.harness.timers, scheduler, default_config());
        service.start();
        transport.open();
        transport.drop();
        expect(stack.harness.timers.size() == 1, "a reconnect timer is pending");
    }
    expect(stack.harness.timers.size() == 0, "the destroyed service cancelled it");
    data_test::advance(stack, 5.0);
    expect(transport.connects() == 1, "nothing ran after destruction");
}

} // namespace

int run_service_tests() {
    connects_and_reports_status();
    topics_are_observables();
    signalr_handshake_gates_the_connection();
    handshake_error_and_server_close_reconnect();
    backoff_grows_caps_and_resets();
    jitter_uses_the_injected_source_only();
    polling_fallback_refreshes_queries_until_reconnected();
    polling_repeats_on_the_interval();
    polling_reason_tells_never_connected_from_dropped();
    messages_invalidate_queries();
    watchdog_drops_a_silent_connection();
    malformed_frames_are_counted_not_fatal();
    stop_and_restart();
    destruction_cancels_timers();
    return net_test::g_failures;
}

} // namespace live_test
