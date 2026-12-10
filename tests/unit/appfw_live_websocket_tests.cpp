// SPDX-License-Identifier: MIT
//
// The WebSocket opening handshake, RFC 6455 framing and the SignalR negotiate parts of ADR-112
// (issue #1535): pure functions and one decoder, checked against the RFC's own examples and against
// hostile input. No socket, no clock, no entropy.

#include "appfw_live_support.hpp"
#include "tessera/appfw/signalr_negotiate.hpp"
#include "tessera/appfw/websocket_frame.hpp"
#include "tessera/appfw/websocket_handshake.hpp"

namespace live_test {
namespace {

using appfw::WebSocketEvent;
using appfw::WebSocketOpcode;
using Kind = WebSocketEvent::Kind;

constexpr appfw::WebSocketMask kMask{0x37, 0xfa, 0x21, 0x3d};

std::string bytes(std::initializer_list<int> values) {
    std::string out;
    for (const int value : values) {
        out.push_back(static_cast<char>(value));
    }
    return out;
}

void url_parsing() {
    auto url = appfw::parse_websocket_url("wss://live.example/hub?x=1");
    expect(url.has_value() && url->secure && url->port == 443 && url->host == "live.example" &&
               url->target == "/hub?x=1" && url->host_header == "live.example",
           "wss defaults to 443 and keeps the query");
    url = appfw::parse_websocket_url("http://localhost:5000");
    expect(url.has_value() && !url->secure && url->port == 5000 && url->target == "/" &&
               url->host_header == "localhost:5000",
           "http maps to ws, a bare host has the root target");
    url = appfw::parse_websocket_url("ws://[::1]:8080/a");
    expect(url.has_value() && url->host == "::1" && url->host_header == "[::1]:8080",
           "an IPv6 literal is bracketed in the Host header");
    url = appfw::parse_websocket_url("ws://h?q=1");
    expect(url.has_value() && url->target == "/?q=1", "a query with no path gets the root path");
    url = appfw::parse_websocket_url("ws://h:80/");
    expect(url.has_value() && url->host_header == "h", "the default port is not repeated");
    for (const char* bad : {"ftp://h/", "h/path", "ws:///x", "ws://h:0/", "ws://h:99999/",
                            "ws://h:/", "ws://u:p@h/", "ws://h/#frag", "ws://[::1/"}) {
        expect(!appfw::parse_websocket_url(bad).has_value(), bad);
    }
}

void handshake_matches_the_rfc_example() {
    expect(appfw::websocket_accept_for("dGhlIHNhbXBsZSBub25jZQ==") ==
               "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=",
           "the accept value of RFC 6455 section 1.3");
    const std::array<std::uint8_t, 16> nonce{'t', 'h', 'e', ' ', 's', 'a', 'm', 'p',
                                             'l', 'e', ' ', 'n', 'o', 'n', 'c', 'e'};
    expect(appfw::websocket_key(nonce) == "dGhlIHNhbXBsZSBub25jZQ==",
           "the key is base64 of 16 bytes");

    const auto url = appfw::parse_websocket_url("wss://live.example/chat");
    const std::string key = appfw::websocket_key(nonce);
    appfw::NetHeaders extra;
    extra.emplace_back("Authorization", "Bearer t");
    const auto request = appfw::websocket_upgrade_request(*url, key, extra);
    expect(request.has_value() &&
               *request == "GET /chat HTTP/1.1\r\nHost: live.example\r\nUpgrade: websocket\r\n"
                           "Connection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                           "Sec-WebSocket-Version: 13\r\nAuthorization: Bearer t\r\n\r\n",
           "the upgrade request, byte for byte");

    for (const auto& [name, value] : appfw::NetHeaders{{"Host", "evil"},
                                                       {"sec-websocket-protocol", "x"},
                                                       {"X-A", "b\r\nInjected: 1"},
                                                       {"bad name", "v"}}) {
        appfw::NetHeaders one;
        one.emplace_back(name, value);
        expect(!appfw::websocket_upgrade_request(*url, key, one).has_value(),
               "a header the handshake owns or that is not wire-safe is refused");
    }
}

void upgrade_response_checks() {
    const std::string key = "dGhlIHNhbXBsZSBub25jZQ==";
    const std::string good = "HTTP/1.1 101 Switching Protocols\r\nupgrade: "
                             "WebSocket\r\nCONNECTION: keep-alive, Upgrade\r\n"
                             "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n";
    auto result = appfw::check_websocket_upgrade(good + "\x81\x01X", key);
    expect(result.status == appfw::WebSocketUpgrade::Accepted && result.head_bytes == good.size() &&
               result.http_status == 101,
           "names and tokens compare case-insensitively; head_bytes stops before the frames");
    expect(appfw::check_websocket_upgrade(good.substr(0, good.size() - 3), key).status ==
               appfw::WebSocketUpgrade::Incomplete,
           "a partial head waits for more bytes");
    result = appfw::check_websocket_upgrade("HTTP/1.1 401 Unauthorized\r\n\r\n", key);
    expect(result.status == appfw::WebSocketUpgrade::NotSwitching && result.http_status == 401,
           "a refusal carries its status");
    expect(appfw::check_websocket_upgrade(
               "HTTP/1.1 101 x\r\nSec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n", key)
                   .status == appfw::WebSocketUpgrade::MissingUpgrade,
           "101 without Upgrade and Connection");
    expect(appfw::check_websocket_upgrade("HTTP/1.1 101 x\r\nUpgrade: websocket\r\nConnection: "
                                          "Upgrade\r\nSec-WebSocket-Accept: nope\r\n\r\n",
                                          key)
                   .status == appfw::WebSocketUpgrade::BadAccept,
           "a wrong accept value");
    expect(appfw::check_websocket_upgrade(std::string(appfw::kMaxUpgradeResponseHead + 1, 'a'), key)
                   .status == appfw::WebSocketUpgrade::NotSwitching,
           "an endless head is refused");
}

void encodes_masked_frames() {
    expect(appfw::websocket_encode_frame(WebSocketOpcode::Text, "Hello", kMask) ==
               bytes({0x81, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58}),
           "the masked Hello of RFC 6455 section 5.7");
    expect(appfw::websocket_encode_pong("Hello", kMask) ==
               bytes({0x8a, 0x85, 0x37, 0xfa, 0x21, 0x3d, 0x7f, 0x9f, 0x4d, 0x51, 0x58}),
           "the masked pong");
    const std::string medium =
        appfw::websocket_encode_frame(WebSocketOpcode::Binary, std::string(300, 'a'), kMask);
    expect(medium.size() == 2 + 2 + 4 + 300 && static_cast<std::uint8_t>(medium[1]) == 0xfe &&
               static_cast<std::uint8_t>(medium[2]) == 0x01 &&
               static_cast<std::uint8_t>(medium[3]) == 0x2c,
           "a 16-bit length");
    const std::string large =
        appfw::websocket_encode_frame(WebSocketOpcode::Binary, std::string(70000, 'a'), kMask);
    expect(large.size() == 2 + 8 + 4 + 70000 && static_cast<std::uint8_t>(large[1]) == 0xff &&
               static_cast<std::uint8_t>(large[7]) == 0x01 &&
               static_cast<std::uint8_t>(large[8]) == 0x11 &&
               static_cast<std::uint8_t>(large[9]) == 0x70,
           "a 64-bit length");
    expect(appfw::websocket_encode_frame(WebSocketOpcode::Text, "a", kMask, false)[0] == '\x01',
           "a non-final frame clears FIN");
    const std::string close = appfw::websocket_encode_close(1000, "bye", kMask);
    expect(close.size() == 2 + 4 + 2 + 3 && static_cast<std::uint8_t>(close[0]) == 0x88,
           "close carries a code then the reason");
    const std::string cut =
        appfw::websocket_encode_close(1000, std::string(122, 'a') + "\xc3\xa9", kMask);
    expect(cut.size() == 2 + 4 + 2 + 122, "a reason is cut before a split multi-byte character");
}

void decodes_messages() {
    appfw::WebSocketFrameDecoder decoder;
    auto events = decoder.feed(bytes({0x81, 0x05, 'H', 'e', 'l', 'l', 'o'}));
    expect(events.size() == 1 && events[0].kind == Kind::Text && events[0].payload == "Hello",
           "an unmasked text frame");
    events = decoder.feed(bytes({0x01, 0x03, 'H', 'e', 'l'}));
    expect(events.empty() && decoder.pending_bytes() == 3, "a fragment is held");
    events = decoder.feed(bytes({0x80, 0x02, 'l', 'o'}));
    expect(events.size() == 1 && events[0].payload == "Hello", "the continuation completes it");

    events = decoder.feed(
        bytes({0x01, 0x03, 'H', 'e', 'l', 0x89, 0x02, 'h', 'i', 0x80, 0x02, 'l', 'o'}));
    expect(events.size() == 2 && events[0].kind == Kind::Ping && events[0].payload == "hi" &&
               events[1].kind == Kind::Text && events[1].payload == "Hello",
           "a ping may sit between fragments");

    const std::string frame = bytes({0x82, 0x03, 1, 2, 3});
    std::vector<WebSocketEvent> collected;
    for (const char c : frame) {
        for (auto& event : decoder.feed(std::string_view(&c, 1))) {
            collected.push_back(std::move(event));
        }
    }
    expect(collected.size() == 1 && collected[0].kind == Kind::Binary &&
               collected[0].payload.size() == 3,
           "a frame fed one byte at a time");

    std::string two = bytes({0x8a, 0x00}) + bytes({0x88, 0x05, 0x03, 0xe8, 'b', 'y', 'e'});
    events = decoder.feed(two);
    expect(events.size() == 2 && events[0].kind == Kind::Pong && events[1].kind == Kind::Close &&
               events[1].code == 1000 && events[1].payload == "bye",
           "two frames in one read, close with code and reason");
    events = decoder.feed(bytes({0x88, 0x00}));
    expect(events.size() == 1 && events[0].code == 1005, "an empty close has no status");

    std::string big = bytes({0x82, 126, 0x01, 0x2c}) + std::string(300, 'x');
    events = decoder.feed(big);
    expect(events.size() == 1 && events[0].payload.size() == 300, "a 16-bit length decodes");
}

void rejects_protocol_violations() {
    struct Case {
        const char* name;
        std::string input;
        std::uint16_t code;
    };
    const Case cases[] = {
        {"a masked server frame", bytes({0x81, 0x81, 1, 2, 3, 4, 'x'}), 1002},
        {"a reserved bit", bytes({0xc1, 0x00}), 1002},
        {"a reserved opcode", bytes({0x83, 0x00}), 1002},
        {"a fragmented control frame", bytes({0x09, 0x00}), 1002},
        {"an oversized control frame", bytes({0x89, 126, 0x00, 0x80}), 1002},
        {"a continuation with no message", bytes({0x80, 0x01, 'x'}), 1002},
        {"a data frame inside a message", bytes({0x01, 0x01, 'a', 0x01, 0x01, 'b'}), 1002},
        {"a 64-bit length with the top bit", bytes({0x82, 127, 0x80, 0, 0, 0, 0, 0, 0, 0}), 1002},
        {"an invalid text message", bytes({0x81, 0x02, 0xc3, 0x28}), 1007},
        {"an overlong UTF-8 form", bytes({0x81, 0x02, 0xc0, 0x80}), 1007},
        {"a surrogate in UTF-8", bytes({0x81, 0x03, 0xed, 0xa0, 0x80}), 1007},
        {"a one byte close payload", bytes({0x88, 0x01, 0x03}), 1002},
        {"a forbidden close code", bytes({0x88, 0x02, 0x03, 0xed}), 1002},
        {"a close reason that is not UTF-8", bytes({0x88, 0x04, 0x03, 0xe8, 0xff, 0xfe}), 1007},
    };
    for (const Case& item : cases) {
        appfw::WebSocketFrameDecoder decoder;
        const auto events = decoder.feed(item.input);
        expect(events.size() == 1 && events[0].kind == Kind::Error && events[0].code == item.code &&
                   decoder.failed(),
               item.name);
        expect(decoder.feed(bytes({0x81, 0x01, 'x'})).empty(),
               "a failed decoder ignores more input");
    }
    // The cap bounds buffering: a header that announces more than the cap fails before the payload.
    appfw::WebSocketFrameDecoder small(16);
    auto events = small.feed(bytes({0x82, 126, 0x01, 0x00}));
    expect(events.size() == 1 && events[0].code == 1009, "an announced length over the cap");
    appfw::WebSocketFrameDecoder reassembly(8);
    events = reassembly.feed(
        bytes({0x01, 0x05, 'a', 'a', 'a', 'a', 'a', 0x80, 0x05, 'b', 'b', 'b', 'b', 'b'}));
    expect(events.size() == 1 && events[0].code == 1009, "a reassembled message over the cap");
    reassembly.reset();
    expect(!reassembly.failed() && reassembly.pending_bytes() == 0,
           "reset starts a new connection");
    expect(appfw::is_valid_utf8("h\xc3\xa9llo \xf0\x9f\x98\x80") &&
               !appfw::is_valid_utf8("\xf4\x90\x80\x80") && !appfw::is_valid_utf8("\xe2\x82"),
           "UTF-8: a four-byte character passes, above U+10FFFF and a truncated one fail");
}

void signalr_negotiation() {
    expect(appfw::signalr_negotiate_url("https://h/hub") ==
               "https://h/hub/negotiate?negotiateVersion=1",
           "negotiate URL");
    expect(appfw::signalr_negotiate_url("https://h/hub/?tenant=a") ==
               "https://h/hub/negotiate?tenant=a&negotiateVersion=1",
           "the hub query is kept, the trailing slash is not doubled");

    auto result = appfw::parse_signalr_negotiate(
        R"({"negotiateVersion":1,"connectionId":"id1","connectionToken":"tok/1",)"
        R"("availableTransports":[{"transport":"ServerSentEvents","transferFormats":["Text"]},)"
        R"({"transport":"WebSockets","transferFormats":["Text","Binary"]}]})");
    expect(result.has_value() && result->negotiate_version == 1 && result->connection_id == "id1" &&
               result->connection_token == "tok/1" && result->websockets_available &&
               !result->redirected(),
           "a version 1 answer");
    expect(appfw::signalr_connect_url("https://h/hub?tenant=a", *result) ==
               "wss://h/hub?tenant=a&id=tok%2F1",
           "the connect URL uses the token, wss and a percent-encoded id");
    expect(appfw::signalr_connect_url("http://h/hub", *result, "a b+c") ==
               "ws://h/hub?id=tok%2F1&access_token=a%20b%2Bc",
           "an access token goes in the query, encoded");

    result = appfw::parse_signalr_negotiate(
        R"({"connectionId":"abc","availableTransports":[{"transport":"WebSockets"}]})");
    expect(result.has_value() && result->negotiate_version == 0 &&
               appfw::signalr_connect_url("http://h/hub", *result) == "ws://h/hub?id=abc",
           "version 0 connects with the connection id");

    result = appfw::parse_signalr_negotiate(R"({"url":"https://svc/hub","accessToken":"jwt"})");
    expect(result.has_value() && result->redirected() &&
               result->redirect_url == "https://svc/hub" && result->access_token == "jwt",
           "a redirect answer is surfaced, not followed");

    for (const char* bad :
         {"not json", "[]", R"({"error":"denied"})", "{}",
          R"({"negotiateVersion":1,"connectionId":"a"})",
          R"({"connectionId":"a","availableTransports":[{"transport":"LongPolling"}]})"}) {
        expect(!appfw::parse_signalr_negotiate(bad).has_value(), bad);
    }
}

} // namespace

int run_websocket_tests() {
    url_parsing();
    handshake_matches_the_rfc_example();
    upgrade_response_checks();
    encodes_masked_frames();
    decodes_messages();
    rejects_protocol_violations();
    signalr_negotiation();
    return net_test::g_failures;
}

} // namespace live_test
