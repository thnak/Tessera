// SPDX-License-Identifier: MIT

#pragma once

#include "dev_session.hpp"
#include "tessera/harness/stdio_transport.hpp"

#include <string>
#include <string_view>

// The `--window` mode: the session in a live window, with the same line protocol on stdin and
// stdout. dev_window.cpp on a build that has the app window host, dev_window_stub.cpp elsewhere.
namespace tessera::dev {

// Runs until the window closes or a `close` request; returns the process exit code.
[[nodiscard]] int serve_window(DevOptions options, bool watch, const std::string& state_name);

// Loads `--state NAME` into a new session and reports dropped cells on stderr (dev_cli.cpp).
[[nodiscard]] bool load_start_state(DevSession& session, const std::string& name);

} // namespace tessera::dev
