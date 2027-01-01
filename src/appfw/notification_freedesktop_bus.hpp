// SPDX-License-Identifier: MIT
//
// Internal: the bounded D-Bus connection of the freedesktop notification back end (issue #1036).
// One transport, SASL EXTERNAL, `Hello`, then calls correlated by serial; every signal read on the
// way goes to one handler. Used only from the back end's worker (or its `step` caller).
//
// It differs from the Secret Service connection in that it also idles on the socket for signals and
// can be cut short: `stop` ends any wait at the next read.

#pragma once

#include "tessera/dbus/address.hpp"
#include "tessera/dbus/transport.hpp"
#include "tessera/dbus/wire.hpp"
#include "tessera/runtime/clock.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw::detail {

struct NotifyMessage {
    dbus::MessageHeader header;
    std::vector<std::uint8_t> body;
    dbus::ByteOrder order = dbus::ByteOrder::Little;

    [[nodiscard]] dbus::MessageReader reader() const {
        return dbus::MessageReader(body, order);
    }
};

struct NotifyCall {
    std::string_view destination;
    std::string_view path;
    std::string_view interface;
    std::string_view member;
    std::string_view signature;
    std::function<void(dbus::MessageWriter&)> body;
};

struct NotifyBusLimits {
    int read_timeout_ms = 50;
    int call_polls = 200;
    int call_seconds = 5;
};

class NotifyBus {
public:
    NotifyBus(dbus::Transport* transport, const runtime::Clock& clock, NotifyBusLimits limits,
              const std::atomic<bool>& stop)
        : transport_(transport),
          clock_(clock),
          limits_(limits),
          stop_(stop) {}

    void set_signal_handler(std::function<void(const NotifyMessage&)> handler) {
        on_signal_ = std::move(handler);
    }

    // Connects, authenticates and says Hello.
    [[nodiscard]] bool open(const dbus::BusAddress& address);

    // One method call. The reply (a return or an error) is accepted only from `owner` or the bus
    // daemon. nullopt: timeout, stop or a dead connection (see `connected`). `owner` is a copy
    // because a signal handled during the wait may replace the caller's.
    [[nodiscard]] std::optional<NotifyMessage> call(const NotifyCall& call, std::string owner);

    // Waits up to `timeout_ms` for bytes and dispatches the complete signals among them.
    void pump(int timeout_ms);

    // False after a transport error or a malformed stream.
    [[nodiscard]] bool connected() const noexcept {
        return alive_;
    }

private:
    // One read. False when nothing arrived (or the connection died).
    bool fill(int timeout_ms);
    [[nodiscard]] std::optional<NotifyMessage> take();
    // Bounded by what is already buffered: no reads.
    void dispatch_buffered();

    dbus::Transport* transport_;
    const runtime::Clock& clock_;
    NotifyBusLimits limits_;
    const std::atomic<bool>& stop_;
    std::function<void(const NotifyMessage&)> on_signal_;
    std::vector<std::uint8_t> in_;
    std::uint32_t serial_ = 0;
    bool alive_ = false;
};

// Text a D-Bus peer accepts: valid UTF-8 without NUL (a bus disconnects a sender otherwise), at
// most `max_bytes`, cut on a character boundary. `escape_markup` covers servers that parse the
// body.
[[nodiscard]] std::string notify_text(std::string_view text, std::size_t max_bytes,
                                      bool escape_markup = false);

} // namespace tessera::appfw::detail
