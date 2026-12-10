// SPDX-License-Identifier: MIT

#include "tessera/appfw/websocket_frame.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw {
namespace {

bool is_control(std::uint8_t opcode) noexcept {
    return (opcode & 0x8u) != 0;
}

bool valid_opcode(std::uint8_t opcode) noexcept {
    return opcode <= 0x2 || (opcode >= 0x8 && opcode <= 0xA);
}

// The close codes RFC 6455 section 7.4 allows on the wire.
bool valid_close_code(std::uint16_t code) noexcept {
    return (code >= 1000 && code <= 1003) || (code >= 1007 && code <= 1011) ||
           (code >= 3000 && code <= 4999);
}

} // namespace

bool is_valid_utf8(std::string_view text) noexcept {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto byte = static_cast<std::uint8_t>(text[i]);
        std::size_t extra = 0;
        std::uint32_t code = 0;
        std::uint32_t minimum = 0;
        if (byte < 0x80) {
            ++i;
            continue;
        }
        if (byte >= 0xC2 && byte <= 0xDF) {
            extra = 1;
            code = byte & 0x1Fu;
            minimum = 0x80;
        } else if (byte >= 0xE0 && byte <= 0xEF) {
            extra = 2;
            code = byte & 0x0Fu;
            minimum = 0x800;
        } else if (byte >= 0xF0 && byte <= 0xF4) {
            extra = 3;
            code = byte & 0x07u;
            minimum = 0x10000;
        } else {
            return false;
        }
        if (i + extra >= text.size()) {
            return false;
        }
        for (std::size_t k = 1; k <= extra; ++k) {
            const auto next = static_cast<std::uint8_t>(text[i + k]);
            if ((next & 0xC0u) != 0x80u) {
                return false;
            }
            code = (code << 6) | (next & 0x3Fu);
        }
        if (code < minimum || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
            return false;
        }
        i += extra + 1;
    }
    return true;
}

std::string websocket_encode_frame(WebSocketOpcode opcode, std::string_view payload,
                                   const WebSocketMask& mask, bool fin) {
    std::string out;
    out.reserve(payload.size() + 14);
    out.push_back(static_cast<char>((fin ? 0x80u : 0u) | static_cast<std::uint8_t>(opcode)));
    const std::size_t size = payload.size();
    if (size < 126) {
        out.push_back(static_cast<char>(0x80u | size));
    } else if (size <= 0xFFFFu) {
        out.push_back(static_cast<char>(0x80u | 126u));
        out.push_back(static_cast<char>((size >> 8) & 0xFFu));
        out.push_back(static_cast<char>(size & 0xFFu));
    } else {
        out.push_back(static_cast<char>(0x80u | 127u));
        for (int shift = 56; shift >= 0; shift -= 8) {
            out.push_back(static_cast<char>((static_cast<std::uint64_t>(size) >> shift) & 0xFFu));
        }
    }
    for (const std::uint8_t byte : mask) {
        out.push_back(static_cast<char>(byte));
    }
    for (std::size_t i = 0; i < size; ++i) {
        out.push_back(static_cast<char>(static_cast<std::uint8_t>(payload[i]) ^ mask[i % 4]));
    }
    return out;
}

std::string websocket_encode_close(std::uint16_t code, std::string_view reason,
                                   const WebSocketMask& mask) {
    std::size_t keep = std::min<std::size_t>(reason.size(), 123);
    while (keep > 0 && keep < reason.size() &&
           (static_cast<std::uint8_t>(reason[keep]) & 0xC0u) == 0x80u) {
        --keep; // do not cut a multi-byte sequence
    }
    std::string payload;
    payload.push_back(static_cast<char>((code >> 8) & 0xFFu));
    payload.push_back(static_cast<char>(code & 0xFFu));
    payload.append(reason.substr(0, keep));
    return websocket_encode_frame(WebSocketOpcode::Close, payload, mask);
}

std::string websocket_encode_pong(std::string_view ping_payload, const WebSocketMask& mask) {
    return websocket_encode_frame(WebSocketOpcode::Pong, ping_payload.substr(0, 125), mask);
}

void WebSocketFrameDecoder::reset() {
    buffer_.clear();
    message_.clear();
    in_message_ = false;
    failed_ = false;
}

bool WebSocketFrameDecoder::fail(std::vector<WebSocketEvent>& out, std::uint16_t code,
                                 std::string reason) {
    failed_ = true;
    buffer_.clear();
    message_.clear();
    in_message_ = false;
    WebSocketEvent event;
    event.kind = WebSocketEvent::Kind::Error;
    event.code = code;
    event.payload = std::move(reason);
    out.push_back(std::move(event));
    return false;
}

bool WebSocketFrameDecoder::control(std::vector<WebSocketEvent>& out, WebSocketOpcode opcode,
                                    std::string payload) {
    WebSocketEvent event;
    if (opcode == WebSocketOpcode::Close) {
        event.kind = WebSocketEvent::Kind::Close;
        event.code = 1005;
        if (payload.size() == 1) {
            return fail(out, 1002, "a close frame payload of one byte");
        }
        if (payload.size() >= 2) {
            event.code = static_cast<std::uint16_t>((static_cast<std::uint8_t>(payload[0]) << 8) |
                                                    static_cast<std::uint8_t>(payload[1]));
            if (!valid_close_code(event.code)) {
                return fail(out, 1002, "a close frame with a status code that is not allowed");
            }
            event.payload = payload.substr(2);
            if (!is_valid_utf8(event.payload)) {
                return fail(out, 1007, "a close reason that is not UTF-8");
            }
        }
    } else {
        event.kind = opcode == WebSocketOpcode::Ping ? WebSocketEvent::Kind::Ping
                                                     : WebSocketEvent::Kind::Pong;
        event.payload = std::move(payload);
    }
    out.push_back(std::move(event));
    return true;
}

bool WebSocketFrameDecoder::frame(std::vector<WebSocketEvent>& out, WebSocketOpcode opcode,
                                  bool fin, std::string payload) {
    if (is_control(static_cast<std::uint8_t>(opcode))) {
        return control(out, opcode, std::move(payload));
    }
    if (opcode == WebSocketOpcode::Continuation) {
        if (!in_message_) {
            return fail(out, 1002, "a continuation frame with no message in progress");
        }
    } else {
        if (in_message_) {
            return fail(out, 1002, "a new data frame inside a fragmented message");
        }
        message_kind_ = opcode;
        in_message_ = true;
    }
    if (message_.size() + payload.size() > max_message_) {
        return fail(out, 1009, "the message exceeds the size cap");
    }
    message_ += payload;
    if (!fin) {
        return true;
    }
    WebSocketEvent event;
    event.kind = message_kind_ == WebSocketOpcode::Text ? WebSocketEvent::Kind::Text
                                                        : WebSocketEvent::Kind::Binary;
    event.payload = std::move(message_);
    message_.clear();
    in_message_ = false;
    if (event.kind == WebSocketEvent::Kind::Text && !is_valid_utf8(event.payload)) {
        return fail(out, 1007, "a text message that is not UTF-8");
    }
    out.push_back(std::move(event));
    return true;
}

std::vector<WebSocketEvent> WebSocketFrameDecoder::feed(std::string_view bytes) {
    std::vector<WebSocketEvent> out;
    if (failed_) {
        return out;
    }
    buffer_.append(bytes);
    std::size_t consumed = 0;
    while (!failed_) {
        const std::size_t available = buffer_.size() - consumed;
        if (available < 2) {
            break;
        }
        const auto b0 = static_cast<std::uint8_t>(buffer_[consumed]);
        const auto b1 = static_cast<std::uint8_t>(buffer_[consumed + 1]);
        const bool fin = (b0 & 0x80u) != 0;
        const std::uint8_t opcode = b0 & 0x0Fu;
        if ((b0 & 0x70u) != 0) {
            fail(out, 1002, "a reserved bit is set");
            break;
        }
        if (!valid_opcode(opcode)) {
            fail(out, 1002, "a reserved opcode");
            break;
        }
        if ((b1 & 0x80u) != 0) {
            fail(out, 1002, "a server frame is masked");
            break;
        }
        std::uint64_t length = b1 & 0x7Fu;
        std::size_t header = 2;
        if (length == 126) {
            header = 4;
        } else if (length == 127) {
            header = 10;
        }
        if (is_control(opcode) && (!fin || length > 125)) {
            fail(out, 1002, "a fragmented or oversized control frame");
            break;
        }
        if (available < header) {
            break;
        }
        if (header == 4) {
            length = (std::uint64_t{static_cast<std::uint8_t>(buffer_[consumed + 2])} << 8) |
                     static_cast<std::uint8_t>(buffer_[consumed + 3]);
        } else if (header == 10) {
            length = 0;
            for (std::size_t k = 0; k < 8; ++k) {
                length = (length << 8) | static_cast<std::uint8_t>(buffer_[consumed + 2 + k]);
            }
            if ((length >> 63) != 0) {
                fail(out, 1002, "a frame length with the top bit set");
                break;
            }
        }
        if (length > max_message_) {
            fail(out, 1009, "a frame exceeds the message cap");
            break;
        }
        if (available < header + length) {
            break; // the payload is bounded by the cap, so waiting here is bounded too
        }
        std::string payload = buffer_.substr(consumed + header, static_cast<std::size_t>(length));
        consumed += header + static_cast<std::size_t>(length);
        frame(out, static_cast<WebSocketOpcode>(opcode), fin, std::move(payload));
    }
    if (!failed_) {
        buffer_.erase(0, consumed);
    }
    return out;
}

} // namespace tessera::appfw
