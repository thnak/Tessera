// SPDX-License-Identifier: MIT

#pragma once

#include "payload.hpp"

#include <filesystem>
#include <string>

namespace tessera::packaging {

// The desktop integration tree (applications/, icons/, mime/) of a Linux payload: the identity's
// .desktop entry and icons plus the declared protocols and file associations.
[[nodiscard]] Result<Tree> desktop_share(const Payload& payload,
                                         const std::filesystem::path& identity_dir);
// The entry with `Exec=` replaced by `command` (field codes are appended when needed).
[[nodiscard]] std::string desktop_with_exec(const Payload& payload, std::string_view entry,
                                            std::string_view command);

} // namespace tessera::packaging
