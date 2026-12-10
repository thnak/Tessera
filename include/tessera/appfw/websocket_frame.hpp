// SPDX-License-Identifier: MIT
//
// RFC 6455 framing for a WebSocket client (ADR-112 remaining slice 1, issue #1535), as pure
// functions and one incremental decoder: no socket, no clock, no entropy. The caller supplies each
// frame's 4 mask bytes (a client must mask, from a CSPRNG in production, fixed in a test), so the
// bytes on the wire are reproducible. A real `LiveTransport` feeds the bytes it reads to the
// decoder and writes what the encoder returns.
//
// The decoder is the strict side: a server frame that is masked, uses a reserved bit or opcode,
// splits or oversizes a control frame, interleaves two messages, carries invalid UTF-8 in a text
// message or a close reason, or exceeds the message cap fails the connection (an Error event with
// the close code to send) and the decoder ignores everything after it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

enum class WebSocketOpcode : std::uint8_t {
    Continuation = 0x0,
    Text = 0x1,
    Binary = 0x2,
    Close = 0x8,
    Ping = 0x9,
    Pong = 0xA,
};

using WebSocketMask = std::array<std::uint8_t, 4>;

// One masked client frame. `payload` of a control frame must be at most 125 bytes (not checked: the
// helpers below build valid ones).
[[nodiscard]] std::string websocket_encode_frame(WebSocketOpcode opcode, std::string_view payload,
                                                 const WebSocketMask& mask, bool fin = true);
// A close frame: 2-byte big-endian code then the reason, truncated to 123 bytes at a UTF-8
// boundary.
[[nodiscard]] std::string websocket_encode_close(std::uint16_t code, std::string_view reason,
                                                 const WebSocketMask& mask);
// The answer to a server ping: a pong with the same payload (at most 125 bytes).
[[nodiscard]] std::string websocket_encode_pong(std::string_view ping_payload,
                                                const WebSocketMask& mask);

// Strict UTF-8: no overlong forms, no surrogates, nothing above U+10FFFF.
[[nodiscard]] bool is_valid_utf8(std::string_view text) noexcept;

struct WebSocketEvent {
    enum class Kind : std::uint8_t { Text, Binary, Ping, Pong, Close, Error };
    Kind kind = Kind::Error;
    // Text and Binary: the whole (reassembled) message. Ping and Pong: the payload. Close: the
    // reason. Error: a short description, never payload bytes.
    std::string payload;
    // Close: the peer's status code (1005 when it sent none). Error: the close code to send back
    // (1002 protocol error, 1007 invalid data, 1009 too big).
    std::uint16_t code = 0;
};

inline constexpr std::size_t kDefaultMaxWebSocketMessage = 1u * 1024u * 1024u;

class WebSocketFrameDecoder {
public:
    explicit WebSocketFrameDecoder(std::size_t max_message_bytes = kDefaultMaxWebSocketMessage)
        : max_message_(max_message_bytes) {}

    // Appends `bytes` and returns every event they complete, in order. A frame split across calls
    // is held until whole. After an Error event the decoder is failed and returns nothing more.
    [[nodiscard]] std::vector<WebSocketEvent> feed(std::string_view bytes);

    [[nodiscard]] bool failed() const noexcept {
        return failed_;
    }
    // Bytes buffered for an incomplete frame, and the bytes of a message being reassembled.
    [[nodiscard]] std::size_t pending_bytes() const noexcept {
        return buffer_.size() + message_.size();
    }
    // A new connection: forgets the buffer, the partial message and the failure.
    void reset();

private:
    bool fail(std::vector<WebSocketEvent>& out, std::uint16_t code, std::string reason);
    bool frame(std::vector<WebSocketEvent>& out, WebSocketOpcode opcode, bool fin,
               std::string payload);
    bool control(std::vector<WebSocketEvent>& out, WebSocketOpcode opcode, std::string payload);

    std::size_t max_message_;
    std::string buffer_;
    std::string message_; // reassembly of a fragmented data message
    WebSocketOpcode message_kind_ = WebSocketOpcode::Text;
    bool in_message_ = false;
    bool failed_ = false;
};

} // namespace tessera::appfw
