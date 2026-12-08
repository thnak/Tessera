// SPDX-License-Identifier: MIT
//
// Reply provenance for every in-tree D-Bus client that correlates a reply by serial.
//
// A serial is chosen by the caller and is visible on the wire, so any other process on the session
// bus can race a forged `MethodReturn`/`Error` carrying the same `reply_serial`. The bus daemon
// sets the `sender` header field on every message it routes and a connection cannot claim another
// connection's unique name, so the sender field is what actually authenticates an answer.
//
// The rule: accept a reply only from the unique-name owner the call was addressed to, or from the
// bus daemon itself (`org.freedesktop.DBus`). The daemon legitimately answers for a well-known name
// with no owner (`ServiceUnknown`/`NameHasNoOwner`) and is the only sender allowed to do so. Empty
// fields fail closed: a message with no sender is never accepted.

#pragma once

#include <string_view>

namespace tessera::dbus {

// The well-known name the bus daemon uses as the sender of its own messages.
inline constexpr std::string_view kBusDaemonName = "org.freedesktop.DBus";

// True when a reply from `actual_sender` may satisfy a call addressed to `expected_owner` (the
// unique name resolved for the destination, or `kBusDaemonName` for a call to the daemon itself).
[[nodiscard]] bool reply_sender_ok(std::string_view expected_owner,
                                   std::string_view actual_sender) noexcept;

} // namespace tessera::dbus
