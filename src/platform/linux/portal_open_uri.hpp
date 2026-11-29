// SPDX-License-Identifier: MIT
//
// A direct `org.freedesktop.portal.OpenURI.OpenURI` call over the in-tree D-Bus client (issue
// #1129). `xdg-open` is the default Linux launcher and already prefers the portal inside a sandbox,
// but a minimal Flatpak or container may ship no `xdg-open` at all; this is the launcher for that
// case, so a URL still reaches the desktop's handler.
//
// The call is a blocking, bounded exchange on one connection, so it belongs on an
// `IoTaskExecutor` worker and never on the UI thread (ADR-021): every read is bounded by one
// deadline, and a bus that goes silent returns false instead of pinning the worker.
//
// `OpenURI` answers with a request handle as soon as the portal accepted the call; the user's
// choice arrives later as a `Response` signal. Accepted-for-handling is what `OpenUrl` reports
// (the Win32 and Linux `xdg-open` paths report the same thing), so the signal is not awaited.

#pragma once

#include "tessera/dbus/transport.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

// The wire bytes of `OpenURI("", url, {})` as a method call with `serial`. Empty when the message
// cannot be framed (an over-long URL). Exposed so a test can pin the exact call.
[[nodiscard]] std::vector<std::uint8_t> build_portal_open_uri_call(std::uint32_t serial,
                                                                   std::string_view url);

// Runs SASL, `Hello` and `OpenURI` on an already-created, unconnected transport that
// `connect`s to `address` (the session bus address). True when the portal replied with a
// method return; false for a bus error (no portal, refused), a protocol fault or the deadline.
// The transport is closed before returning.
[[nodiscard]] bool portal_open_uri(dbus::Transport& transport, const dbus::BusAddress& address,
                                   std::string_view url, int timeout_ms);

// The production entry: the session bus from the environment over the POSIX socket transport.
// False when there is no session bus.
[[nodiscard]] bool portal_open_uri_session(const std::string& url, int timeout_ms);

// The first executable named `program` in the `:`-separated `path_list`, or empty. Pure over its
// argument so a test can point it at a temp directory; the caller passes `getenv("PATH")`.
[[nodiscard]] std::string find_program_in_path(std::string_view program,
                                               std::string_view path_list);

} // namespace tessera::appfw
