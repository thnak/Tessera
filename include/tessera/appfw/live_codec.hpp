// SPDX-License-Identifier: MIT
//
// `LiveCodec`: the wire dialect over a `LiveTransport` (ADR-112). Two ship:
//
//   * `make_envelope_codec()`: plain WebSocket JSON. Server to client
//   `{"topic":"t","data":<json>}`,
//     client to server `{"op":"subscribe","topic":"t"}` / `{"op":"unsubscribe",...}`, liveness
//     `{"op":"ping"}` answered by `{"op":"pong"}`, `{"op":"close"}` from the server. No handshake.
//   * `make_signalr_json_codec()`: the SignalR JSON hub protocol (version 1): records end in 0x1E,
//     a `{"protocol":"json","version":1}` handshake answered by `{}` (or `{"error":...}`), a server
//     invocation (`type` 1) delivers its `target` as the topic and its `arguments` as the payload,
//     `type` 6 is a ping, `type` 7 a server close. Subscribing is a hub invocation of a
//     configurable target (default `Subscribe`), since SignalR has no wire-level topic. A client
//     publish is the envelope `{"op":"publish","topic":t,"data":D}` or a hub invocation of a
//     configurable target (default `Publish`) with `[topic, D]`.
//
// A payload is always JSON text: one argument is that value, several are a JSON array. A codec is
// stateful per connection (`reset()` starts a new one); it allocates per frame, never per frame
// of a static UI.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

struct LiveEvent {
    enum class Kind : std::uint8_t { HandshakeOk, HandshakeError, Message, Ping, Close, Malformed };
    Kind kind = Kind::Malformed;
    std::string topic;   // Message
    std::string payload; // Message: JSON text
    std::string text;    // HandshakeError / Close / Malformed: a reason, never payload bytes
};

class LiveCodec {
public:
    virtual ~LiveCodec() = default;

    virtual void reset() = 0;
    // The first frame to send after the connection opens; empty when the dialect has none (the
    // connection is then usable at once).
    [[nodiscard]] virtual std::string handshake() const = 0;
    [[nodiscard]] virtual std::string subscribe(std::string_view topic) const = 0;
    [[nodiscard]] virtual std::string unsubscribe(std::string_view topic) const = 0;
    [[nodiscard]] virtual std::string ping_reply() const = 0;
    // Client to server: `payload` (JSON text) on `topic`. Empty when the payload is not valid JSON,
    // so a caller never puts a broken frame on the wire.
    [[nodiscard]] virtual std::string publish(std::string_view topic,
                                              std::string_view payload) const = 0;
    // One transport frame may carry several events (SignalR batches records). A malformed record is
    // a Malformed event; it never throws and never aborts the rest of the frame.
    [[nodiscard]] virtual std::vector<LiveEvent> decode(std::string_view frame) = 0;
};

[[nodiscard]] std::unique_ptr<LiveCodec> make_envelope_codec();

struct SignalRConfig {
    std::string subscribe_target = "Subscribe";
    std::string unsubscribe_target = "Unsubscribe";
    std::string publish_target = "Publish";
};
[[nodiscard]] std::unique_ptr<LiveCodec> make_signalr_json_codec(SignalRConfig config = {});

} // namespace tessera::appfw
