// SPDX-License-Identifier: MIT

#include "secret_service_bus.hpp"
#include "tessera/dbus/auth.hpp"

#include <array>
#include <span>
#include <utility>

namespace tessera::appfw::detail {
namespace {

constexpr std::size_t kReadChunkBytes = 4096;
constexpr std::size_t kMaxQueuedSignals = 16;

std::unexpected<SecretError> bus_fail(SecretErrorCode code, std::string_view step) {
    return std::unexpected(SecretError{code, step, 0});
}

std::uint32_t read_u32(const std::uint8_t* bytes, bool big_endian) {
    if (big_endian) {
        return (static_cast<std::uint32_t>(bytes[0]) << 24U) |
               (static_cast<std::uint32_t>(bytes[1]) << 16U) |
               (static_cast<std::uint32_t>(bytes[2]) << 8U) | static_cast<std::uint32_t>(bytes[3]);
    }
    return static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8U) |
           (static_cast<std::uint32_t>(bytes[2]) << 16U) |
           (static_cast<std::uint32_t>(bytes[3]) << 24U);
}

// The size of the first complete message in `bytes`, 0 when more is needed, or nullopt-like
// SIZE_MAX when the stream is not D-Bus or a bound is exceeded.
constexpr std::size_t kBadFrame = static_cast<std::size_t>(-1);

std::size_t frame_size(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 16) {
        return 0;
    }
    if (bytes[0] != 'l' && bytes[0] != 'B') {
        return kBadFrame;
    }
    const bool big = bytes[0] == 'B';
    const std::size_t body = read_u32(bytes.data() + 4, big);
    const std::size_t fields = read_u32(bytes.data() + 12, big);
    if (fields > dbus::kMaxWireFieldBytes || body > dbus::kMaxWireBody) {
        return kBadFrame;
    }
    const std::size_t total = ((16 + fields + 7U) & ~std::size_t{7U}) + body;
    if (total > dbus::kMaxWireMessage) {
        return kBadFrame;
    }
    return total <= bytes.size() ? total : 0;
}

} // namespace

SecretErrorCode map_bus_error(std::string_view name) noexcept {
    if (name == "org.freedesktop.DBus.Error.ServiceUnknown" ||
        name == "org.freedesktop.DBus.Error.NameHasNoOwner" ||
        name == "org.freedesktop.DBus.Error.Disconnected") {
        return SecretErrorCode::Unavailable;
    }
    if (name == "org.freedesktop.Secret.Error.IsLocked" ||
        name == "org.freedesktop.DBus.Error.AccessDenied" ||
        name == "org.freedesktop.DBus.Error.AuthFailed") {
        return SecretErrorCode::AccessDenied;
    }
    if (name == "org.freedesktop.Secret.Error.NoSuchObject") {
        return SecretErrorCode::NotFound;
    }
    return SecretErrorCode::Backend;
}

std::expected<void, SecretError> SecretBus::open(const dbus::BusAddress& address,
                                                 std::string_view step) {
    if (transport_ == nullptr || !transport_->connect(address)) {
        return bus_fail(SecretErrorCode::Unavailable, step);
    }
    dbus::AuthClient auth(dbus::external_identity(dbus::current_uid()));
    const auto request = auth.initial_request();
    if (!request) {
        return bus_fail(SecretErrorCode::Backend, step);
    }
    if (!transport_->write_all(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(request->data()), request->size()))) {
        return bus_fail(SecretErrorCode::Unavailable, step);
    }
    int polls = 100;
    std::array<std::uint8_t, kReadChunkBytes> buffer{};
    std::vector<std::uint8_t> reply;
    while (auth.phase() != dbus::AuthPhase::Complete) {
        const auto read = transport_->read_some(buffer, read_timeout_ms_);
        if (!read) {
            if (read.error() == dbus::TransportError::WouldBlock && --polls > 0) {
                continue;
            }
            return bus_fail(SecretErrorCode::Unavailable, step);
        }
        const auto phase = auth.consume(std::span<const std::uint8_t>(buffer.data(), *read), reply);
        if (!phase) {
            return bus_fail(SecretErrorCode::AccessDenied, step);
        }
    }
    if (!reply.empty() && !transport_->write_all(reply)) {
        return bus_fail(SecretErrorCode::Unavailable, step);
    }
    const auto hello = call(BusCall{"org.freedesktop.DBus",
                                    "/org/freedesktop/DBus",
                                    "org.freedesktop.DBus",
                                    "Hello",
                                    "",
                                    {}},
                            100, step);
    if (!hello) {
        return std::unexpected(hello.error());
    }
    return {};
}

std::expected<void, SecretError> SecretBus::fill(int& polls, std::string_view step) {
    std::array<std::uint8_t, kReadChunkBytes> buffer{};
    for (;;) {
        const auto read = transport_->read_some(buffer, read_timeout_ms_);
        if (read) {
            if (*read == 0) {
                continue;
            }
            if (in_.size() + *read > dbus::kMaxWireMessage) {
                return bus_fail(SecretErrorCode::Backend, step);
            }
            in_.insert(in_.end(), buffer.begin(),
                       buffer.begin() + static_cast<std::ptrdiff_t>(*read));
            return {};
        }
        if (read.error() != dbus::TransportError::WouldBlock) {
            return bus_fail(SecretErrorCode::Unavailable, step);
        }
        if (--polls <= 0) {
            return bus_fail(SecretErrorCode::Backend, step);
        }
    }
}

std::expected<BusMessage, SecretError> SecretBus::next(int& polls, std::string_view step) {
    for (;;) {
        const std::size_t size = frame_size(in_);
        if (size == kBadFrame) {
            return bus_fail(SecretErrorCode::Backend, step);
        }
        if (size != 0) {
            const auto parsed = dbus::parse_message(std::span<const std::uint8_t>(in_).first(size));
            if (!parsed) {
                return bus_fail(SecretErrorCode::Backend, step);
            }
            BusMessage out;
            out.header = parsed->header;
            out.body.assign(parsed->body.begin(), parsed->body.end());
            out.order = in_[0] == 'B' ? dbus::ByteOrder::Big : dbus::ByteOrder::Little;
            in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(size));
            return out;
        }
        if (auto filled = fill(polls, step); !filled) {
            return std::unexpected(filled.error());
        }
    }
}

std::expected<BusMessage, SecretError> SecretBus::call(const BusCall& call, int polls,
                                                       std::string_view step) {
    dbus::MessageHeader header;
    header.type = dbus::MessageType::MethodCall;
    header.serial = ++serial_;
    header.destination = std::string(call.destination);
    header.path = std::string(call.path);
    header.interface = std::string(call.interface);
    header.member = std::string(call.member);
    header.signature = std::string(call.signature);
    dbus::MessageWriter writer;
    if (!writer.begin_message(header)) {
        return bus_fail(SecretErrorCode::Backend, step);
    }
    if (call.body) {
        call.body(writer);
    }
    if (!writer.end_message() || !transport_->write_all(writer.bytes())) {
        return bus_fail(SecretErrorCode::Backend, step);
    }
    for (;;) {
        auto message = next(polls, step);
        if (!message) {
            return message;
        }
        const auto& h = message->header;
        if ((h.type == dbus::MessageType::MethodReturn || h.type == dbus::MessageType::Error) &&
            h.reply_serial == header.serial) {
            if (h.type == dbus::MessageType::Error) {
                return bus_fail(map_bus_error(h.error_name), step);
            }
            return message;
        }
        if (h.type == dbus::MessageType::Signal && signals_.size() < kMaxQueuedSignals) {
            signals_.push_back(std::move(*message));
        }
    }
}

std::expected<BusMessage, SecretError> SecretBus::wait_signal(std::string_view path,
                                                              std::string_view member, int polls,
                                                              std::string_view step) {
    for (;;) {
        for (auto it = signals_.begin(); it != signals_.end(); ++it) {
            if (it->header.path == path && it->header.member == member) {
                BusMessage found = std::move(*it);
                signals_.erase(it);
                return found;
            }
        }
        auto message = next(polls, step);
        if (!message) {
            return message;
        }
        if (message->header.type == dbus::MessageType::Signal &&
            signals_.size() < kMaxQueuedSignals) {
            signals_.push_back(std::move(*message));
        }
    }
}

void SecretBus::close() {
    if (transport_ != nullptr) {
        transport_->close();
    }
}

} // namespace tessera::appfw::detail
