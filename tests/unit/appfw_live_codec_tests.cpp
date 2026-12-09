// SPDX-License-Identifier: MIT
//
// The two wire dialects of ADR-112: plain WebSocket envelopes and the SignalR JSON hub protocol.

#include "appfw_live_support.hpp"

namespace live_test {
namespace {

using Kind = appfw::LiveEvent::Kind;

void envelope_encodes_and_decodes() {
    auto codec = appfw::make_envelope_codec();
    expect(codec->handshake().empty(), "the envelope dialect has no handshake");
    expect(codec->subscribe("orders") == R"({"op":"subscribe","topic":"orders"})",
           "subscribe frame");
    expect(codec->unsubscribe("orders") == R"({"op":"unsubscribe","topic":"orders"})",
           "unsubscribe frame");
    expect(codec->ping_reply() == R"({"op":"pong"})", "pong frame");

    auto events = codec->decode(R"({"topic":"orders","data":{"id":7,"ok":true}})");
    expect(events.size() == 1 && events[0].kind == Kind::Message && events[0].topic == "orders" &&
               events[0].payload == R"({"id":7,"ok":true})",
           "a data frame is a message with canonical JSON payload");
    events = codec->decode(R"({"op":"ping"})");
    expect(events.size() == 1 && events[0].kind == Kind::Ping, "ping");
    events = codec->decode(R"({"op":"close","reason":"bye"})");
    expect(events.size() == 1 && events[0].kind == Kind::Close && events[0].text == "bye",
           "close carries the reason");
    expect(codec->decode("not json")[0].kind == Kind::Malformed, "garbage is malformed");
    expect(codec->decode(R"({"x":1})")[0].kind == Kind::Malformed, "unknown shape is malformed");
}

void signalr_handshake_and_invocations() {
    auto codec = appfw::make_signalr_json_codec();
    expect(codec->handshake() == rs(R"({"protocol":"json","version":1})"), "the handshake request");
    expect(codec->subscribe("t") == rs(R"({"type":1,"target":"Subscribe","arguments":["t"]})"),
           "subscribe is a hub invocation");

    auto events = codec->decode(rs("{}"));
    expect(events.size() == 1 && events[0].kind == Kind::HandshakeOk, "empty object accepts");

    events = codec->decode(rs(R"({"type":1,"target":"price","arguments":[{"p":1.5}]})") +
                           rs(R"({"type":1,"target":"multi","arguments":[1,"a"]})") +
                           rs(R"({"type":6})"));
    expect(events.size() == 3, "one frame can carry several records");
    expect(events[0].kind == Kind::Message && events[0].topic == "price" &&
               events[0].payload == R"({"p":1.5})",
           "a single argument is the payload");
    expect(events[1].payload == R"([1,"a"])", "several arguments are a JSON array");
    expect(events[2].kind == Kind::Ping, "type 6 is a ping");
    expect(codec->ping_reply() == rs(R"({"type":6})"), "ping reply");

    events = codec->decode(rs(R"({"type":7,"error":"shutdown"})"));
    expect(events.size() == 1 && events[0].kind == Kind::Close && events[0].text == "shutdown",
           "type 7 is a server close");
    expect(codec->decode(rs(R"({"type":3,"invocationId":"1"})")).empty(),
           "completion records are not topic events");
    expect(codec->decode(rs("[1]"))[0].kind == Kind::Malformed, "a non-object record");
    expect(codec->decode(R"({"type":6})")[0].kind == Kind::Malformed, "an unterminated record");
    expect(codec->decode(rs(R"({"type":1,"target":"x"})"))[0].kind == Kind::Malformed,
           "an invocation without arguments");
}

void signalr_handshake_error_and_reset() {
    auto codec = appfw::make_signalr_json_codec();
    auto events = codec->decode(rs(R"({"error":"Unsupported protocol"})"));
    expect(events.size() == 1 && events[0].kind == Kind::HandshakeError &&
               events[0].text == "Unsupported protocol",
           "a handshake error is surfaced");
    // After a reset the next record is a handshake again, not a hub message.
    codec->reset();
    expect(codec->decode(rs("{}"))[0].kind == Kind::HandshakeOk, "reset restarts the handshake");
    expect(codec->decode(rs("{}"))[0].kind == Kind::Malformed,
           "after the handshake a record needs a type");

    appfw::SignalRConfig config;
    config.subscribe_target = "Join";
    auto custom = appfw::make_signalr_json_codec(config);
    expect(custom->subscribe("room") == rs(R"({"type":1,"target":"Join","arguments":["room"]})"),
           "the subscribe target is configurable");
}

void publish_frames_carry_canonical_json() {
    auto envelope = appfw::make_envelope_codec();
    expect(envelope->publish("orders", R"( { "id" : 1 } )") ==
               R"({"op":"publish","topic":"orders","data":{"id":1}})",
           "an envelope publish embeds the payload as JSON, not as a string");
    expect(envelope->publish("t", "not json").empty(), "a payload that is not JSON is refused");
    expect(envelope->publish("t", "").empty(), "an empty payload is refused");

    auto signalr = appfw::make_signalr_json_codec();
    expect(signalr->publish("orders", "[1,2]") ==
               rs(R"({"type":1,"target":"Publish","arguments":["orders",[1,2]]})"),
           "a SignalR publish is an invocation of the publish target");
    appfw::SignalRConfig config;
    config.publish_target = "Send";
    expect(appfw::make_signalr_json_codec(config)->publish("x", "1") ==
               rs(R"({"type":1,"target":"Send","arguments":["x",1]})"),
           "the publish target is configurable");
    expect(signalr->publish("t", "{").empty(), "a truncated payload is refused");
}

} // namespace

int run_codec_tests() {
    publish_frames_carry_canonical_json();
    envelope_encodes_and_decodes();
    signalr_handshake_and_invocations();
    signalr_handshake_error_and_reset();
    return net_test::g_failures;
}

} // namespace live_test
