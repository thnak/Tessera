// SPDX-License-Identifier: MIT
//
// Internal: a blocking, bounded D-Bus request/reply connection for the Secret Service back end
// (ADR-078, issue #841). It is the synchronous cousin of `AtspiSession`: one transport, SASL
// EXTERNAL, `Hello`, then calls correlated by serial. It runs only on an executor thread, so it may
// block; it reads the HAL steady clock only to enforce wall-clock deadlines.
//
// **Reply provenance (issue #1485).** A serial is visible on the wire, so any other process on the
// session bus can race a forged `MethodReturn`/`Error` with our `reply_serial`. A reply is accepted
// only when its bus-provided `sender` is the unique-name owner the call was addressed to (or the
// bus daemon itself); `dbus::reply_sender_ok` states the rule. The owner is captured when the bus
// is opened: `Hello` (directly after authentication) answers with the connection's unique name, and
// `GetNameOwner` resolves the service before the first call to it. Capturing it once, rather than
// per call, is what keeps the check from being raced by a name-owner change between the call and
// the reply.
//
// **Bounds.** Every wait is both a count of `read_some` polls and a wall-clock deadline
// (`dbus::PollBudget`). The count alone does not bound a peer that always has a complete message
// ready; the deadline does.

#pragma once

#include "tessera/appfw/secret_store.hpp"
#include "tessera/dbus/address.hpp"
#include "tessera/dbus/poll_budget.hpp"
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
    // `clock` is the HAL steady clock unless a test injects one; it is read only for deadlines.
    SecretBus(std::unique_ptr<dbus::Transport> transport, int read_timeout_ms,
              const runtime::Clock* clock)
        : transport_(std::move(transport)),
          read_timeout_ms_(read_timeout_ms),
          clock_(clock) {}

    // Connects, authenticates, says Hello and learns our unique name. `Unavailable` when there is
    // no bus to talk to.
    [[nodiscard]] std::expected<void, SecretError> open(const dbus::BusAddress& address,
                                                        std::string_view step);

    // Sends one method call and waits, bounded by `budget`, for its reply. An error reply becomes a
    // `SecretError` (see `map_bus_error`); other traffic is queued for `wait_signal`. A reply whose
    // sender is not the destination's owner is dropped, never accepted.
    [[nodiscard]] std::expected<BusMessage, SecretError>
    call(const BusCall& call, dbus::PollBudget budget, std::string_view step);

    // Waits, bounded by `budget`, for a signal with this path and member (queued or new).
    [[nodiscard]] std::expected<BusMessage, SecretError> wait_signal(std::string_view path,
                                                                     std::string_view member,
                                                                     dbus::PollBudget budget,
                                                                     std::string_view step);

    void close();

private:
    [[nodiscard]] std::expected<void, SecretError> fill(dbus::PollBudget& budget,
                                                        std::string_view step);
    [[nodiscard]] std::expected<BusMessage, SecretError> next(dbus::PollBudget& budget,
                                                              std::string_view step);
    // Sends `call` and returns the first reply with its serial whose sender passes the provenance
    // rule. A call addressed to the bus daemon (notably `Hello`, whose reply is where the
    // connection's unique name is learned) skips the check: the daemon is always acceptable.
    [[nodiscard]] std::expected<BusMessage, SecretError>
    exchange(const BusCall& call, dbus::PollBudget budget, std::string_view step);
    // Resolves `org.freedesktop.secrets` to its current unique-name owner. A missing owner is
    // reported to `open` as `Unavailable` (no keystore here); a transport fault stays `Backend`.
    [[nodiscard]] std::expected<void, SecretError> resolve_owner(std::string_view step);

    std::unique_ptr<dbus::Transport> transport_;
    int read_timeout_ms_ = 50;
    const runtime::Clock* clock_ = nullptr;
    std::uint32_t serial_ = 0;
    std::vector<std::uint8_t> in_;
    std::deque<BusMessage> signals_;
    // Our connection's unique name, from the `Hello` reply. Unused by the rule (the daemon is
    // always an acceptable sender) but kept for diagnostics and future destination checks.
    std::string unique_name_;
    // The unique name `org.freedesktop.secrets` resolves to, captured before the first call.
    std::string service_owner_;
};

// A D-Bus error name to a typed secret error. ServiceUnknown/NameHasNoOwner are "no keystore".
[[nodiscard]] SecretErrorCode map_bus_error(std::string_view error_name) noexcept;

} // namespace tessera::appfw::detail
