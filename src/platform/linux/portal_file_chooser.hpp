// SPDX-License-Identifier: MIT
//
// `org.freedesktop.portal.FileChooser` over the in-tree D-Bus client (issue #1247,
// docs/specs/platform-shell-v1.md section 5). The Linux `ShellService` dialog back end: OpenFile
// (with `directory=true` for folder picks) and SaveFile, with the title, filters, default
// directory, suggested name and multi-select the spec's dialog structs carry.
//
// One blocking, bounded exchange on one connection, so it runs on an `IoTaskExecutor` worker and
// never on the UI thread (ADR-021). Every read is bounded by one deadline and the cancellation
// token is polled between slices, so a silent bus or a cancelled picker cannot pin a worker.
//
// `portal_choose_file` is exposed as a function over an injected transport and address, exactly
// like `portal_open_uri` (find the portal owner, match the response signal by path and sender), so
// the loopback suite pins the wire call and the response handling without a bus daemon.

#pragma once

#include "tessera/appfw/shell_backend.hpp"
#include "tessera/dbus/address.hpp"
#include "tessera/dbus/transport.hpp"
#include "tessera/runtime/async.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

// The wire bytes of one `OpenFile`/`SaveFile` method call with `serial`. `handle_token` becomes the
// portal's request handle suffix (the caller makes it unique per call). Empty when the request
// cannot be framed.
[[nodiscard]] std::vector<std::uint8_t>
build_portal_file_chooser_call(std::uint32_t serial, const DialogRequest& request,
                               std::string_view handle_token);

// Turns a portal `uris` entry (`file:///...`, percent-encoded) into the local absolute path. Empty
// for a non-file URI, a remote authority, an invalid escape or a NUL byte.
[[nodiscard]] std::string decode_portal_file_uri(std::string_view uri);

// Runs SASL, `Hello`, `GetNameOwner`, the `Request.Response` match rule and the FileChooser call on
// an already-created, unconnected transport that `connect`s to `address`. True when a Response
// arrived (including the user-cancelled response code); `result` then carries the paths or
// `cancelled`. False for a bus/protocol failure, a refused/error call or a cancelled token.
[[nodiscard]] bool portal_choose_file(dbus::Transport& transport, const dbus::BusAddress& address,
                                      const DialogRequest& request,
                                      runtime::CancellationToken token, int timeout_ms,
                                      DialogResult& result);

// The production entry: the session bus from the environment over the POSIX socket transport. A
// failed session or list resolves to `cancelled = true` (contract 4: no path, no error).
[[nodiscard]] DialogResult portal_choose_file_session(const DialogRequest& request,
                                                      runtime::CancellationToken token,
                                                      int timeout_ms);

} // namespace tessera::appfw
