// SPDX-License-Identifier: MIT

#pragma once

#include <span>
#include <string_view>

namespace tessera::packaging {

// `tessera package`: `args` are the arguments after the subcommand. Returns the exit code.
int run_package(std::span<const std::string_view> args);

} // namespace tessera::packaging
