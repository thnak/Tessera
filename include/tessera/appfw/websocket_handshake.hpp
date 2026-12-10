// SPDX-License-Identifier: MIT
//
// The client side of the RFC 6455 opening handshake, as pure functions (ADR-112 remaining slice 1,
// issue #1535): parse a ws/wss URL, build the upgrade request, and check the server's answer. No
// socket, clock or entropy source lives here: the caller supplies the 16 key bytes, so a test is
// deterministic and a real transport (a vendored library, or the browser WebSocket in Wasm) can
// reuse or ignore it. TLS is the transport's business; `wss` only sets `WebSocketUrl::secure`.
#pragma once

#include "tessera/appfw/net_types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace tessera::appfw {

struct WebSocketUrl {
    bool secure = false; // wss, or https spelled for a SignalR client
    std::string host;    // without brackets for an IPv6 literal
    std::uint16_t port = 80;
    std::string target = "/"; // path and query, never empty
    // What goes in the Host header: host, bracketed for IPv6, and :port only when not the default.
    std::string host_header;
};

// ws, wss, http and https are accepted (http maps to ws, https to wss). A fragment, user info, an
// empty host, a port outside 1..65535 or any other scheme is an error value with a reason.
[[nodiscard]] std::expected<WebSocketUrl, std::string> parse_websocket_url(std::string_view url);

// Sec-WebSocket-Key: the base64 of 16 caller-supplied bytes.
[[nodiscard]] std::string websocket_key(const std::array<std::uint8_t, 16>& nonce);
// Sec-WebSocket-Accept for `key`: base64(SHA-1(key + the RFC 6455 GUID)).
[[nodiscard]] std::string websocket_accept_for(std::string_view key);

// The GET request, ending in the blank line. `extra` carries Authorization, Cookie and so on; a
// name or value that is not wire-safe (valid_header_name / valid_header_value) or a name the
// handshake owns (Host, Upgrade, Connection, Sec-WebSocket-*) is an error value, so a caller
// cannot inject a field or break the upgrade.
[[nodiscard]] std::expected<std::string, std::string>
websocket_upgrade_request(const WebSocketUrl& url, std::string_view key, const NetHeaders& extra);

enum class WebSocketUpgrade : std::uint8_t {
    Accepted,       // 101 with a matching accept: `head_bytes` is where frame bytes begin
    Incomplete,     // the response head is not complete yet: read more
    NotSwitching,   // a status other than 101 (a redirect, 401, a proxy that blocks upgrades), or a
                    // head over the cap
    MissingUpgrade, // 101 without `Upgrade: websocket` / `Connection: Upgrade`
    BadAccept,      // Sec-WebSocket-Accept absent or not the value for `key`
};

struct WebSocketUpgradeResult {
    WebSocketUpgrade status = WebSocketUpgrade::Incomplete;
    std::size_t head_bytes = 0; // bytes of the head including the blank line (Accepted only)
    int http_status = 0;        // the status line's code when it parsed, else 0
};

inline constexpr std::size_t kMaxUpgradeResponseHead = 16u * 1024u;

// `bytes` is everything read so far; the head may be followed by frame bytes.
[[nodiscard]] WebSocketUpgradeResult check_websocket_upgrade(std::string_view bytes,
                                                             std::string_view key);

} // namespace tessera::appfw
