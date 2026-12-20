// SPDX-License-Identifier: MIT

// The `--used-hooks` build report (issue #1559): sorted built-in hook names used by the compiled
// module, one per line, for `tessera_add_app` to merge into the app variant manifest.

#pragma once

#include "regenerate.hpp"

#include <string>

namespace tessera::compiler::codegen::cli::internal {

// Writes `outcome.used_hooks` one per line to `path`; on failure reports and sets exit code 2.
void write_used_hooks(const std::string& path, Outcome& outcome);

} // namespace tessera::compiler::codegen::cli::internal
