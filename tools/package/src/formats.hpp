// SPDX-License-Identifier: MIT

#pragma once

#include "payload.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// One writer per artifact format (docs/specs/packaging-v1.md section 5).
namespace tessera::packaging {

struct BuildOptions {
    std::filesystem::path out;  // artifacts
    std::filesystem::path work; // scratch, removed and recreated per format
    std::filesystem::path appimage_runtime;
    std::string icon_svg; // the app's SVG master, or the framework default mark
    std::string flatpak_runtime_version = "25.08";
    std::string sign_command; // "{file}" is replaced by the quoted artifact path
    std::int64_t mtime = 315532800;
};

struct BuildResult {
    std::vector<std::filesystem::path> artifacts;
    std::vector<std::string> notes; // what a format could not do here, and why
};

[[nodiscard]] Result<void> build_tarball(const Payload& payload, const BuildOptions& options,
                                         BuildResult& result);
[[nodiscard]] Result<void> build_portable(const Payload& payload, const BuildOptions& options,
                                          BuildResult& result);
[[nodiscard]] Result<void> build_appimage(const Payload& payload, const BuildOptions& options,
                                          BuildResult& result);
[[nodiscard]] Result<void> build_flatpak(const Payload& payload, const BuildOptions& options,
                                         BuildResult& result);
[[nodiscard]] Result<void> build_msix(const Payload& payload, const BuildOptions& options,
                                      BuildResult& result);
[[nodiscard]] Result<void> build_msi(const Payload& payload, const BuildOptions& options,
                                     BuildResult& result);
// Runs the signing hook on `file`, when one was given.
[[nodiscard]] Result<void> sign_file(const BuildOptions& options,
                                     const std::filesystem::path& file);

} // namespace tessera::packaging
