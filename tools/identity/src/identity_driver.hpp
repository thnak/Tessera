// SPDX-License-Identifier: MIT

#pragma once

#include "app_identity.hpp"
#include "app_identity_emit.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace tessera::identity {

struct GenerateOptions {
    std::filesystem::path project_root;
    std::filesystem::path out_dir;
    std::vector<Platform> platforms; // empty: every platform
    bool check_only = false;         // compare with out_dir instead of writing
};

struct GenerateResult {
    std::vector<Diagnostic> diagnostics;
    std::vector<OutFile> files;     // everything that was (or would be) written
    std::vector<std::string> stale; // check_only: files that are missing or differ
    [[nodiscard]] bool ok() const noexcept {
        return !has_errors(diagnostics);
    }
};

// Reads `tessera.json` under project_root, validates the identity (fields, then the icon files),
// builds the icon set (an override PNG as written, every other size rendered from the SVG master or
// the default mark), emits the platform files and writes them under out_dir (or, with check_only,
// reports which differ). Nothing is written when any error was found.
[[nodiscard]] GenerateResult generate_identity(const GenerateOptions& options);

// Validation alone (fields and icon files), as `tessera_identity check` runs it.
[[nodiscard]] ParseResult check_project(const std::filesystem::path& project_root);

} // namespace tessera::identity
