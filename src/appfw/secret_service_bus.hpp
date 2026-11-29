// SPDX-License-Identifier: MIT
//
// Internal: a blocking, bounded D-Bus request/reply connection for the Secret Service back end
// (ADR-078, issue #841). It is the synchronous cousin of `AtspiSession`: one transport, SASL
// EXTERNAL, `Hello`, then calls correlated by serial. It runs only on an executor thread, so it may
// block; it never reads a clock. Every wait is a count of `read_some` polls, so a test with a
// scripted peer is fully deterministic and a wedged peer ends in a bounded number of reads.

#pragma once

#include "tessera/appfw/secret_store.hpp"
#include "tessera/dbus/address.hpp"
#include "tessera/dbus/transport.hpp"
#include "tessera/dbus/wire.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw::detail {

struct BusMessage {
    dbus::MessageHeader header;
    std::vector<std::uint8_t> body;
    dbus::ByteOrder order = dbus::ByteOrder::Little;

    [[nodiscard]] dbus::MessageReader reader() const {
        return dbus::MessageReader(body, order);
    }
};

struct BusCall {
    std::string_view destination;
    std::string_view path;
    std::string_view interface;
    std::string_view member;
    std::string_view signature;
    std::function<void(dbus::MessageWriter&)> body;
};

class SecretBus {
public:
    SecretBus(std::unique_ptr<dbus::Transport> transport, int read_timeout_ms)
        : transport_(std::move(transport)),
          read_timeout_ms_(read_timeout_ms) {}

    // Connects, authenticates and says Hello. `Unavailable` when there is no bus to talk to.
    [[nodiscard]] std::expected<void, SecretError> open(const dbus::BusAddress& address,
                                                        std::string_view step);

    // Sends one method call and waits up to `polls` empty reads for its reply. An error reply
    // becomes a `SecretError` (see `map_bus_error`); other traffic is queued for `wait_signal`.
    [[nodiscard]] std::expected<BusMessage, SecretError> call(const BusCall& call, int polls,
                                                              std::string_view step);

    // Waits for a signal with this path and member (queued or new).
    [[nodiscard]] std::expected<BusMessage, SecretError>
    wait_signal(std::string_view path, std::string_view member, int polls, std::string_view step);

    void close();

private:
    [[nodiscard]] std::expected<void, SecretError> fill(int& polls, std::string_view step);
    [[nodiscard]] std::expected<BusMessage, SecretError> next(int& polls, std::string_view step);

    std::unique_ptr<dbus::Transport> transport_;
    int read_timeout_ms_ = 50;
    std::uint32_t serial_ = 0;
    std::vector<std::uint8_t> in_;
    std::deque<BusMessage> signals_;
};

// A D-Bus error name to a typed secret error. ServiceUnknown/NameHasNoOwner are "no keystore".
[[nodiscard]] SecretErrorCode map_bus_error(std::string_view error_name) noexcept;

} // namespace tessera::appfw::detail
