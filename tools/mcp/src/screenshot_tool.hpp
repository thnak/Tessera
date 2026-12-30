// SPDX-License-Identifier: MIT

#pragma once

#include "tool_registry.hpp"
#include "tool_session.hpp"

#include <string_view>

// `screenshot` (docs/specs/mcp-server-v1.md section 7, issue #1147): the open project folder
// rendered by the native `tessera_preview --png`, run as a child process. The picture is
// best-effort evidence of what the engine draws on this machine's device and fonts, never a golden.
namespace tessera::mcp {

inline constexpr std::string_view kScreenshotDirectory = ".tessera/screenshots";

// True for the `name` argument's alphabet: 1 to 64 of letters, digits, `_` and `-`. It is a file
// stem, so no separator, dot or drive can reach the path.
[[nodiscard]] bool is_screenshot_name(std::string_view name) noexcept;

// Renders the open project at the session viewport into `.tessera/screenshots/<name>.png` under the
// project root. `name` must satisfy `is_screenshot_name`.
[[nodiscard]] ToolResult run_screenshot_tool(SessionState& state, std::string_view name);

} // namespace tessera::mcp
