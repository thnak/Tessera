// SPDX-License-Identifier: MIT

#include "secret_service_bus.hpp"
#include "tessera/dbus/auth.hpp"
#include "tessera/dbus/reply.hpp"
#include "tessera/runtime/steady_clock.hpp"

#include <array>
#include <span>
#include <utility>

namespace tessera::appfw::detail {
namespace {

constexpr std::size_t kReadChunkBytes = 4096;
constexpr std::size_t kMaxQueuedSignals = 16;

// `open` is a fixed handshake (AUTH, Hello, GetNameOwner), not user-paced, so one fixed budget
// bounds it; the owner lookup must not be allowed to stretch a probe.
constexpr double kOpenBudgetSeconds = 5.0;
constexpr int kOpenPolls = 100;

constexpr std::string_view kDaemonDestination = "org.freedesktop.DBus";
constexpr std::string_view kDaemonPath = "/org/freedesktop/DBus";
constexpr std::string_view kDaemonInterface = "org.freedesktop.DBus";
constexpr std::string_view kServiceName = "org.freedesktop.secrets";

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
    dbus::PollBudget budget{kOpenPolls, kOpenBudgetSeconds, 0.0};
    budget.begin(clock_->now_seconds());
    dbus::AuthClient auth(dbus::external_identity(dbus::current_uid()));
    const auto request = auth.initial_request();
    if (!request) {
        return bus_fail(SecretErrorCode::Backend, step);
    }
    if (!transport_->write_all(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(request->data()), request->size()))) {
        return bus_fail(SecretErrorCode::Unavailable, step);
    }
    std::array<std::uint8_t, kReadChunkBytes> buffer{};
    std::vector<std::uint8_t> reply;
    while (auth.phase() != dbus::AuthPhase::Complete) {
        if (budget.expired(clock_->now_seconds())) {
            return bus_fail(SecretErrorCode::Unavailable, step);
        }
        const auto read = transport_->read_some(buffer, read_timeout_ms_);
        if (!read) {
            if (read.error() != dbus::TransportError::WouldBlock || !budget.spend_poll()) {
                return bus_fail(SecretErrorCode::Unavailable, step);
            }
            continue;
        }
        const auto phase = auth.consume(std::span<const std::uint8_t>(buffer.data(), *read), reply);
        if (!phase) {
            return bus_fail(SecretErrorCode::AccessDenied, step);
        }
    }
    if (!reply.empty() && !transport_->write_all(reply)) {
        return bus_fail(SecretErrorCode::Unavailable, step);
    }
    // `Hello` answers with our unique name. Its reply is the one answer the provenance rule cannot
    // check up front: the daemon is the addressee and is always an acceptable sender, so the rule
    // still applies, and the reply is the source of the name.
    const auto hello = exchange(
        BusCall{kDaemonDestination, kDaemonPath, kDaemonInterface, "Hello", "", {}}, budget, step);
    if (!hello) {
        return std::unexpected(hello.error());
    }
    if (!dbus::reply_sender_ok(kDaemonDestination, hello->header.sender)) {
        return bus_fail(SecretErrorCode::Backend, step);
    }
    unique_name_ = std::string(hello->reader().read_string());
    if (unique_name_.empty()) {
        return bus_fail(SecretErrorCode::Backend, step);
    }
    // Resolve the service owner now, before any Secret Service call, so every later reply can be
    // checked against a name captured ahead of the race (issue #1485). A missing owner is the
    // daemon's not-on-the-bus error: report it as `Unavailable` (the caller's "no keystore") rather
    // than as a transport fault, which is what an unreachable bus means.
    if (auto resolved = resolve_owner(step); !resolved) {
        if (resolved.error().code == SecretErrorCode::Backend) {
            return bus_fail(SecretErrorCode::Unavailable, step);
        }
        return std::unexpected(resolved.error());
    }
    return {};
}

std::expected<void, SecretError> SecretBus::resolve_owner(std::string_view step) {
    BusCall get_owner{kDaemonDestination, kDaemonPath, kDaemonInterface, "GetNameOwner", "s", {}};
    get_owner.body = [](dbus::MessageWriter& w) { w.write_string(kServiceName); };
    dbus::PollBudget budget{kOpenPolls, kOpenBudgetSeconds, 0.0};
    budget.begin(clock_->now_seconds());
    auto reply = exchange(get_owner, budget, step);
    if (!reply) {
        return std::unexpected(reply.error());
    }
    if (!dbus::reply_sender_ok(kDaemonDestination, reply->header.sender)) {
        return bus_fail(SecretErrorCode::Backend, step);
    }
    const std::string_view owner = reply->reader().read_string();
    if (owner.empty()) {
        return bus_fail(SecretErrorCode::Unavailable, step);
    }
    service_owner_ = std::string(owner);
    return {};
}

std::expected<void, SecretError> SecretBus::fill(dbus::PollBudget& budget, std::string_view step) {
    std::array<std::uint8_t, kReadChunkBytes> buffer{};
    for (;;) {
        // The deadline is checked before every read, not only on WouldBlock: a peer that always
        // has a complete message to hand back never reports WouldBlock, so waiting for a count to
        // run out would hold the worker forever (issue #1485).
        if (budget.expired(clock_->now_seconds())) {
            return bus_fail(SecretErrorCode::Backend, step);
        }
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
        // An empty read means the peer is quiet right now, not that it is gone: the next fill
        // re-checks the deadline before reading again, and the poll count bounds a wait whose
        // deadline is disabled.
        if (!budget.spend_poll()) {
            return bus_fail(SecretErrorCode::Backend, step);
        }
    }
}

std::expected<BusMessage, SecretError> SecretBus::next(dbus::PollBudget& budget,
                                                       std::string_view step) {
    for (;;) {
        if (budget.expired(clock_->now_seconds())) {
            return bus_fail(SecretErrorCode::Backend, step);
        }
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
        if (auto filled = fill(budget, step); !filled) {
            return std::unexpected(filled.error());
        }
    }
}

std::expected<BusMessage, SecretError>
SecretBus::exchange(const BusCall& call, dbus::PollBudget budget, std::string_view step) {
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
    // The daemon's answers are always acceptable, so a call to the daemon needs no check here; a
    // call to the service expects its captured unique name. `Hello` is a call to the daemon, so its
    // reply (which is where the connection's name is learned) passes without a known owner.
    const bool to_daemon = call.destination == kDaemonDestination;
    const std::string_view expected = to_daemon ? std::string_view{} : service_owner_;
    if (!to_daemon && expected.empty()) {
        return bus_fail(SecretErrorCode::Unavailable, step);
    }
    for (;;) {
        auto message = next(budget, step);
        if (!message) {
            return message;
        }
        const auto& h = message->header;
        if ((h.type == dbus::MessageType::MethodReturn || h.type == dbus::MessageType::Error) &&
            h.reply_serial == header.serial) {
            if (!to_daemon && !dbus::reply_sender_ok(expected, h.sender)) {
                // A reply to our serial from anyone else is forged or stale. It is dropped: the
                // wait continues to the deadline, so a peer that only ever races replies ends in a
                // timeout rather than satisfying the call (issue #1485).
                continue;
            }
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

std::expected<BusMessage, SecretError> SecretBus::call(const BusCall& call, dbus::PollBudget budget,
                                                       std::string_view step) {
    budget.begin(clock_->now_seconds());
    const auto message = exchange(call, budget, step);
    if (!message) {
        return message;
    }
    if (message->header.type == dbus::MessageType::Error) {
        return bus_fail(map_bus_error(message->header.error_name), step);
    }
    return message;
}

std::expected<BusMessage, SecretError> SecretBus::wait_signal(std::string_view path,
                                                              std::string_view member,
                                                              dbus::PollBudget budget,
                                                              std::string_view step) {
    budget.begin(clock_->now_seconds());
    for (;;) {
        for (auto it = signals_.begin(); it != signals_.end(); ++it) {
            if (it->header.path == path && it->header.member == member) {
                BusMessage found = std::move(*it);
                signals_.erase(it);
                return found;
            }
        }
        auto message = next(budget, step);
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
