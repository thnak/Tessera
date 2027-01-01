// SPDX-License-Identifier: MIT

#pragma once

#include "regenerate.hpp"
#include "tessera/compiler/ir/module.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::cli::detail {

// ADR-040 decision item 6: the developer files are written once, never edited afterwards. A missing
// `<Component>.hpp/.cpp` is scaffolded (unless `check_only`); an existing one is only checked, and
// a binding it does not define or a stale `// bind::<id>` marker is reported as a warning.
// `developer_dir` is where the project's own classes live (--dev-dir; `output_dir` by default);
// a component declared under one of `package_roots` keeps its scaffold in `output_dir` (#1224).
void handle_developer_files(const ir::IrModule& module, const std::filesystem::path& output_dir,
                            const std::filesystem::path& developer_dir,
                            const std::vector<std::string>& package_roots, bool check_only,
                            bool verbose, Outcome& outcome);

// `--developer-unit` (gap V-23): writes the translation unit that compiles the developer classes
// the build does not list yet. `compiled_sources` is the file of `--compiled-sources`, one path per
// line. With no developer directory the classes are in `output_dir` and the amalgamation already
// includes them, so the unit is empty.
void write_developer_unit(const ir::IrModule& module, const std::filesystem::path& developer_dir,
                          const std::vector<std::string>& package_roots,
                          const std::filesystem::path& unit,
                          const std::filesystem::path& compiled_sources, Outcome& outcome);

} // namespace tessera::compiler::codegen::cli::detail
