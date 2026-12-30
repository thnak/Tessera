// SPDX-License-Identifier: MIT

#pragma once

#include "dev_session.hpp"
#include "tessera/harness/protocol.hpp"

#include <string>
#include <string_view>

// The dev session's commands over the harness line protocol (its request and response envelope;
// docs/guides/dev-tool.md lists them).
namespace tessera::dev {

struct DevReply {
    std::string line;
    bool close = false;
};

[[nodiscard]] DevReply handle_request(DevSession& session, std::string_view line);

// True for a request that reads the project again: a window builds that off thread first.
[[nodiscard]] bool reloads(std::string_view line);

// The error reply to `request`, for work that failed after `handle_request` answered.
[[nodiscard]] std::string failed_reply(std::string_view request, std::string_view message);

// An unsolicited line: `{"event":name,...}` with the outcome of the last reload.
[[nodiscard]] std::string reload_event(DevSession& session, std::string_view name, bool ok);

} // namespace tessera::dev
