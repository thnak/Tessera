// SPDX-License-Identifier: MIT
//
// The seam under `LiveService` (ADR-112, issue #1535): one live, text-framed, bidirectional
// connection. A WebSocket back end plugs in here; the service never sees a socket, a thread or a
// platform header, so the whole state machine is tested against `FakeLiveTransport` with no
// network.
//
// Contract for an implementation:
//   * `connect` never blocks. It returns false when the attempt is refused before anything started
//     (the sink is then never called); otherwise exactly one `on_open` or one `on_closed` follows.
//   * every sink call is made on the thread that drains the completion queue (the UI thread);
//   * after `close()` returns, the sink is never called again for that connection;
//   * a frame is one complete text message.
#pragma once

#include "tessera/appfw/net_types.hpp"

#include <string>
#include <string_view>

namespace tessera::appfw {

struct LiveEndpoint {
    // ws:// or wss:// (or the http(s) spelling a SignalR client negotiates over).
    std::string url;
    // Handshake request headers (Authorization, Cookie, ...). Values are redacted in diagnostics.
    NetHeaders headers;
};

class LiveTransportSink {
public:
    virtual ~LiveTransportSink() = default;
    virtual void on_open() = 0;
    virtual void on_frame(std::string_view text) = 0;
    // `clean` is a normal close handshake; false is a drop (reset, timeout, TLS failure, refused).
    virtual void on_closed(bool clean, std::string_view reason) = 0;
};

class LiveTransport {
public:
    virtual ~LiveTransport() = default;
    [[nodiscard]] virtual bool connect(const LiveEndpoint& endpoint, LiveTransportSink& sink) = 0;
    // False when there is no open connection.
    virtual bool send(std::string_view text) = 0;
    virtual void close() = 0;
};

} // namespace tessera::appfw
