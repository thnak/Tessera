// SPDX-License-Identifier: MIT

#pragma once

#include "payload.hpp"

#include <string>

// The per-user (default) and per-machine installer of the Linux tarball, and its uninstaller
// (docs/specs/packaging-v1.md section 4). Both are POSIX sh.
namespace tessera::packaging {

[[nodiscard]] std::string install_script(const Payload& payload);
[[nodiscard]] std::string uninstall_script(const Payload& payload);

} // namespace tessera::packaging
