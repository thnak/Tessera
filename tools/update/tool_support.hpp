// SPDX-License-Identifier: MIT
#pragma once

#include "tessera/appfw/update/publish.hpp"
#include "tessera/hal/filesystem.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace tool {

using Options = std::map<std::string, std::string>;

[[nodiscard]] std::optional<tessera::appfw::update::Seed> random_seed();
// Creates `path`, readable by its owner only, and refuses to overwrite.
[[nodiscard]] bool write_secret(const std::string& path, std::string_view text);
[[nodiscard]] std::optional<tessera::appfw::update::Seed> read_seed(tessera::hal::FileSystem& files,
                                                                    const std::string& path);
[[nodiscard]] int client_command(const std::string& command, Options& options,
                                 tessera::hal::FileSystem& files);

} // namespace tool
