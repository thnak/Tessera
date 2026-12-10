// SPDX-License-Identifier: MIT
//
// The SignalR connection setup that precedes the hub protocol (ADR-112 remaining slice 2, issue
// #1535): the `POST <hub>/negotiate` request URL, parsing its JSON answer, and the WebSocket URL a
// transport then connects to. Pure functions over strings: the HTTP round trip itself is the
// app's `NetClient`, so a test needs no network. Redirect answers (`url` plus `accessToken`, the
// Azure SignalR Service shape) are surfaced, not followed; the caller re-negotiates against the new
// URL, bounded by `kMaxSignalRRedirects`.
#pragma once

#include <expected>
#include <string>
#include <string_view>

namespace tessera::appfw {

inline constexpr int kMaxSignalRRedirects = 100; // the reference client's own bound

struct SignalRNegotiation {
    int negotiate_version = 0;
    std::string connection_id;
    // Negotiate version 1 only: the value the connect URL's `id` carries (it differs from the id).
    std::string connection_token;
    bool websockets_available = false;
    // A redirect answer: re-negotiate against `redirect_url` with `access_token` as the bearer.
    std::string redirect_url;
    std::string access_token;

    [[nodiscard]] bool redirected() const noexcept {
        return !redirect_url.empty();
    }
};

// `<hub>/negotiate?negotiateVersion=1`, keeping the hub URL's own query (before the path's end of
// the target) and without doubling a trailing slash.
[[nodiscard]] std::string signalr_negotiate_url(std::string_view hub_url);

// The negotiate answer body. An `error` member, a non-object body, a missing connection id (and no
// redirect), or an answer that offers no WebSockets transport is an error value with a reason.
[[nodiscard]] std::expected<SignalRNegotiation, std::string>
parse_signalr_negotiate(std::string_view body);

// The URL for the WebSocket: http becomes ws and https becomes wss, the hub URL's query is kept and
// `id=<token or id>` is added. `access_token` (a browser WebSocket cannot send a header) is added
// as a percent-encoded query value when non-empty.
[[nodiscard]] std::string signalr_connect_url(std::string_view hub_url,
                                              const SignalRNegotiation& negotiation,
                                              std::string_view access_token = {});

} // namespace tessera::appfw
