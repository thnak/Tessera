// SPDX-License-Identifier: MIT

#include "notification_freedesktop_bus.hpp"
#include "tessera/dbus/auth.hpp"
#include "tessera/dbus/poll_budget.hpp"
#include "tessera/dbus/reply.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <utility>

namespace tessera::appfw::detail {
namespace {

constexpr std::size_t kReadChunkBytes = 4096;

// Length of the well-formed UTF-8 sequence at `at`, or 0. Overlong forms, surrogates and values
// past U+10FFFF are rejected, as the bus rejects them.
std::size_t utf8_length(std::string_view text, std::size_t at) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[at + i]); };
    const unsigned char lead = byte(0);
    if (lead < 0x80) {
        return lead == 0 ? 0 : 1;
    }
    const std::size_t length = lead >= 0xc2 && lead <= 0xdf   ? 2
                               : lead >= 0xe0 && lead <= 0xef ? 3
                               : lead >= 0xf0 && lead <= 0xf4 ? 4
                                                              : 0;
    if (length == 0 || at + length > text.size()) {
        return 0;
    }
    for (std::size_t i = 1; i < length; ++i) {
        if ((byte(i) & 0xc0) != 0x80) {
            return 0;
        }
    }
    const unsigned char second = byte(1);
    if ((lead == 0xe0 && second < 0xa0) || (lead == 0xed && second > 0x9f) ||
        (lead == 0xf0 && second < 0x90) || (lead == 0xf4 && second > 0x8f)) {
        return 0;
    }
    return length;
}

} // namespace

std::string notify_text(std::string_view text, std::size_t max_bytes, bool escape_markup) {
    std::string out;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t length = utf8_length(text, at);
        std::string_view piece = length == 0 ? std::string_view("?") : text.substr(at, length);
        if (escape_markup && length == 1) {
            piece = text[at] == '&'   ? std::string_view("&amp;")
                    : text[at] == '<' ? std::string_view("&lt;")
                    : text[at] == '>' ? std::string_view("&gt;")
                                      : piece;
        }
        if (out.size() + piece.size() > max_bytes) {
            break;
        }
        out += piece;
        at += length == 0 ? 1 : length;
    }
    return out;
}

bool NotifyBus::open(const dbus::BusAddress& address) {
    if (transport_ == nullptr || !transport_->connect(address)) {
        return false;
    }
    alive_ = true;
    dbus::AuthClient auth(dbus::external_identity(dbus::current_uid()));
    const auto request = auth.initial_request();
    if (!request || !transport_->write_all(std::span<const std::uint8_t>(
                        reinterpret_cast<const std::uint8_t*>(request->data()), request->size()))) {
        alive_ = false;
        return false;
    }
    dbus::PollBudget budget{limits_.call_polls, static_cast<double>(limits_.call_seconds), 0.0};
    budget.begin(clock_.now_seconds());
    std::array<std::uint8_t, kReadChunkBytes> buffer{};
    std::vector<std::uint8_t> reply;
    while (auth.phase() != dbus::AuthPhase::Complete) {
        if (stop_.load() || budget.expired(clock_.now_seconds())) {
            alive_ = false;
            return false;
        }
        const auto read = transport_->read_some(buffer, limits_.read_timeout_ms);
        if (!read) {
            if (read.error() != dbus::TransportError::WouldBlock || !budget.spend_poll()) {
                alive_ = false;
                return false;
            }
            continue;
        }
        if (!auth.consume(std::span<const std::uint8_t>(buffer.data(), *read), reply)) {
            alive_ = false;
            return false;
        }
    }
    if (!reply.empty() && !transport_->write_all(reply)) {
        alive_ = false;
        return false;
    }
    const auto hello = call(
        {dbus::kBusDaemonName, "/org/freedesktop/DBus", dbus::kBusDaemonName, "Hello", "", {}}, {});
    if (!hello || hello->header.type != dbus::MessageType::MethodReturn) {
        alive_ = false;
    }
    return alive_;
}

std::optional<NotifyMessage> NotifyBus::call(const NotifyCall& request, std::string owner) {
    if (!alive_) {
        return std::nullopt;
    }
    dbus::MessageHeader header;
    header.type = dbus::MessageType::MethodCall;
    header.serial = ++serial_;
    header.destination = std::string(request.destination);
    header.path = std::string(request.path);
    header.interface = std::string(request.interface);
    header.member = std::string(request.member);
    header.signature = std::string(request.signature);
    dbus::MessageWriter writer;
    if (!writer.begin_message(header)) {
        return std::nullopt;
    }
    if (request.body) {
        request.body(writer);
    }
    if (!writer.end_message()) {
        return std::nullopt;
    }
    if (!transport_->write_all(writer.bytes())) {
        alive_ = false;
        return std::nullopt;
    }
    dbus::PollBudget budget{limits_.call_polls, static_cast<double>(limits_.call_seconds), 0.0};
    budget.begin(clock_.now_seconds());
    // The deadline is checked before every message, so a peer that always has one ready cannot hold
    // the wait open (issue #1485).
    while (alive_ && !stop_.load() && !budget.expired(clock_.now_seconds())) {
        auto message = take();
        if (!message) {
            if (!fill(limits_.read_timeout_ms)) {
                (void)budget.spend_poll();
            }
            continue;
        }
        const dbus::MessageHeader& h = message->header;
        if (h.type == dbus::MessageType::Signal) {
            if (on_signal_) {
                on_signal_(*message);
            }
            continue;
        }
        const bool reply =
            h.type == dbus::MessageType::MethodReturn || h.type == dbus::MessageType::Error;
        const std::string_view expected =
            request.destination == dbus::kBusDaemonName ? dbus::kBusDaemonName : owner;
        if (reply && h.reply_serial == header.serial && dbus::reply_sender_ok(expected, h.sender)) {
            return message;
        }
    }
    return std::nullopt;
}

void NotifyBus::pump(int timeout_ms) {
    if (!alive_) {
        return;
    }
    // What an earlier read left behind goes first, so it does not wait out the next one.
    dispatch_buffered();
    (void)fill(timeout_ms);
    dispatch_buffered();
}

void NotifyBus::dispatch_buffered() {
    while (auto message = take()) {
        if (message->header.type == dbus::MessageType::Signal && on_signal_) {
            on_signal_(*message);
        }
    }
}

bool NotifyBus::fill(int timeout_ms) {
    std::array<std::uint8_t, kReadChunkBytes> buffer{};
    const auto read = transport_->read_some(buffer, timeout_ms);
    if (!read) {
        alive_ = read.error() == dbus::TransportError::WouldBlock;
        return false;
    }
    // `take` runs between reads, so the buffer only ever holds one partial message plus a chunk.
    if (in_.size() + *read > dbus::kMaxWireMessage + kReadChunkBytes) {
        alive_ = false;
        return false;
    }
    in_.insert(in_.end(), buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(*read));
    return *read != 0;
}

std::optional<NotifyMessage> NotifyBus::take() {
    if (in_.empty()) {
        return std::nullopt;
    }
    const auto window =
        std::span<const std::uint8_t>(in_).first(std::min(in_.size(), dbus::kMaxWireMessage));
    const auto parsed = dbus::parse_message(window);
    if (!parsed) {
        if (parsed.error() != dbus::WireError::Truncated || in_.size() >= dbus::kMaxWireMessage) {
            alive_ = false;
            in_.clear();
        }
        return std::nullopt;
    }
    NotifyMessage out;
    out.header = parsed->header;
    out.body.assign(parsed->body.begin(), parsed->body.end());
    out.order = in_[0] == 'B' ? dbus::ByteOrder::Big : dbus::ByteOrder::Little;
    in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(parsed->consumed));
    return out;
}

} // namespace tessera::appfw::detail
