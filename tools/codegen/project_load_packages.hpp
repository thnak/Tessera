// SPDX-License-Identifier: MIT

#pragma once

#include "project_identity.hpp"
#include "project_load.hpp"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

// The package half of the folder loader (project_load.hpp). A package root is not part of the
// project's own files: a component library holds hundreds of them and an application imports a
// handful. So the walk skips the configured roots and this unit reads only what the project's
// sources reach through their imports, which is the closure the codegen driver compiles
// (`load_source_files`), stylesheets included.
namespace tessera::compiler::codegen::cli::internal {

// Appends to `texts` (project-relative path, bytes) every package file the texts already in it
// reach. A package's files are read from `<root>/<package root>` when the project holds it, else
// from `<packages_dir>/<name>`, the folder a native build stages it from. A file that exists in
// neither is left out: the preview walk and the lowering name the missing import.
[[nodiscard]] std::optional<ProjectLoadError>
load_package_closure(const std::filesystem::path& root,
                     const std::vector<PackageRootSpec>& packages,
                     const std::filesystem::path& packages_dir,
                     std::vector<std::pair<std::string, std::string>>& texts);

} // namespace tessera::compiler::codegen::cli::internal
