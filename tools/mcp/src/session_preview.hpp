// SPDX-License-Identifier: MIT

#pragma once

#include "mcp_protocol.hpp"
#include "tool_registry.hpp"
#include "tool_session.hpp"

#include <expected>
#include <string_view>

// The folder-mode preview dispatch of `session.cpp`, split out when the whole-project branches
// pushed that unit past the size limit (the `session_companions` pattern). `snapshot`,
// `query_style` and `pick` without a `source` argument preview the open project folder through
// the shared loader; this unit owns only that branch's argument rules, so the in-memory path in
// `session.cpp` stays one reading.
namespace tessera::mcp {

// Answers `screenshot`, or a preview tool call that carries no `source`, or nullopt when the call
// is not one (the caller then runs the in-memory path). A malformed folder-mode call (bad
// `uiId`/`x`/`y`) is a protocol error; a failed folder load is a tool error the caller wraps.
[[nodiscard]] std::optional<std::expected<ToolResult, RpcError>>
run_preview_project_call(SessionState& state, const JsonValue& arguments, std::string_view name);

} // namespace tessera::mcp
