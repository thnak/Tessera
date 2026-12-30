// SPDX-License-Identifier: MIT

#pragma once

#include "dev_host.hpp"
#include "project_load.hpp"
#include "scene_canvas_evaluation.hpp"
#include "tessera/runtime/async.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The two halves of a reload. `build_reload()` reads and compiles the project from a value and
// touches no session, so it may run on a worker; `DevSession::apply_reload()` swaps the result in
// on the session's thread.
namespace tessera::dev {

struct ReloadRequest {
    std::filesystem::path project;
    std::filesystem::path packages_dir;
    std::vector<std::filesystem::path> sheets; // attached like the app's C++ attaches them
    std::vector<std::filesystem::path> fonts;  // watched only: a session loads its fonts once
    std::filesystem::path theme_asset;         // empty: tessera.json `assets.theme`
    // Set for a file check: nothing is built when the watched files still have this signature.
    std::optional<std::uint64_t> unless_signature;
};

struct ReloadBuild {
    bool skipped = false; // unchanged or cancelled: there is nothing to apply
    std::uint64_t signature = 0;
    std::vector<std::filesystem::path> watched;
    std::optional<DevDiagnostic> failed; // the project or a file of it could not be read
    std::filesystem::path theme_file;
    std::string theme_text;
    std::optional<cli::LoadedProject> loaded;
    std::vector<std::pair<std::string, std::string>> attached; // the sheets' names and texts
    std::unique_ptr<cli::CanvasEvaluation> evaluation;
    std::vector<DevDiagnostic> compile; // the compiler's own errors when the evaluation failed
};

// Cancellation is checked between the stages, so a superseded or abandoned build ends early.
[[nodiscard]] ReloadBuild build_reload(const ReloadRequest& request,
                                       const tessera::runtime::CancellationToken& token = {});

// Names, sizes and write times of the project folder and the files given beside it.
[[nodiscard]] std::uint64_t project_signature(const std::filesystem::path& project,
                                              const std::vector<std::filesystem::path>& watched);

// The compiler's diagnostics document of a project that does not compile.
[[nodiscard]] std::vector<DevDiagnostic> compile_diagnostics(const cli::ProjectInput& project);

// The loaded project with the attached sheets; `views` backs their span.
[[nodiscard]] cli::ProjectInput
reload_input(const cli::LoadedProject& loaded,
             const std::vector<std::pair<std::string, std::string>>& attached,
             std::vector<cli::ProjectFile>& views);

} // namespace tessera::dev
