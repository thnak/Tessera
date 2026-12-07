// SPDX-License-Identifier: MIT

#pragma once

#include "compile_tools.hpp"
#include "mcp_protocol.hpp"

#include <expected>
#include <vector>

namespace tessera::mcp {

// Validates the `get_ir` `files` argument (an array of {path, text}) into companion sources,
// enforcing the shared 1 MiB input limit across all entries (#1204).
[[nodiscard]] std::expected<std::vector<CompanionSource>, RpcError>
parse_companion_files(const JsonValue& list);

} // namespace tessera::mcp
