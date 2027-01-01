// SPDX-License-Identifier: MIT

// Loading the sources of a codegen run: the named .tsx inputs and their import closure. Split out
// of `regenerate.cpp` for the same reason `regenerate_emit.cpp` was: that unit is at its size
// baseline, and a new file must not push it over.

#pragma once

#include "project_identity.hpp"
#include "regenerate.hpp"
#include "regenerate_source_file.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <memory>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {

// Reads every input and, when the project has a salt or package roots, the files its imports name.
// Reports and sets the outcome's exit code (2) on a setup failure and returns an empty list. The
// caller finishes the sources with `detail::finish_sources` once every file is parsed, then checks
// their diagnostics.
[[nodiscard]] std::vector<std::unique_ptr<detail::SourceFile>>
load_source_files(const Options& options, const ProjectIdentity& identity,
                  const jsx::FrontEndOptions& front_end, const services::ServicesManifest* services,
                  Outcome& outcome);

// Without an id salt or package roots a run compiles only the files it was given (issue #70), so a
// relative import of a file that is on disk stays unresolved; says so on that diagnostic.
void hint_unfollowed_import(jsx::Diagnostic& diagnostic, bool project_paths);

} // namespace tessera::compiler::codegen::cli::internal
