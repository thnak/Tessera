// SPDX-License-Identifier: MIT

#pragma once

#include "app_identity.hpp"
#include "common.hpp"
#include "package_config.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// The install layout every format carries (docs/specs/packaging-v1.md section 2), which is the one
// the updater switches (updates-and-distribution-v1.md section 3):
//
//   <name>[.exe]     the launcher, the stable path shortcuts point at
//   current          the active slot, "a" or "b"
//   slots/a/         the payload: executable, resources, licenses/, share/, payload.json
namespace tessera::packaging {

enum class Os : std::uint8_t { Linux, Windows };

struct PayloadInput {
    std::filesystem::path project;
    std::filesystem::path executable;
    std::filesystem::path launcher;
    std::filesystem::path licenses;
    std::filesystem::path identity_dir; // tessera_identity output for `os`
    identity::AppIdentity identity;
    PackageConfig config;
    Os os = Os::Linux;
    std::string arch;
};

struct Payload {
    identity::AppIdentity identity;
    PackageConfig config; // with the data defaults applied
    Os os = Os::Linux;
    std::string arch;
    std::string exe_name; // "notes" or "notes.exe"
    Tree root;            // the install layout
    Tree share;           // the desktop integration files (also under slots/a/share): Linux only
    std::vector<std::string> warnings;
};

[[nodiscard]] std::string_view to_string(Os os) noexcept;
[[nodiscard]] Result<Payload> build_payload(const PayloadInput& input);
// "<name>-<version>-<os>-<arch>"
[[nodiscard]] std::string artifact_stem(const Payload& payload);
// The entry of `tree` at `path`, or nullptr.
[[nodiscard]] const Entry* find_entry(const Tree& tree, std::string_view path);

} // namespace tessera::packaging
