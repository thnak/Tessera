// SPDX-License-Identifier: MIT
//
// The CLI's one-file output modes (`--emit-ir`, `--emit-library-cpp`, `--style-coverage`): each
// writes exactly one file and generates no per-component C++. Split out of regenerate.cpp, which is
// at its size limit.

#pragma once

#include "project_identity.hpp"
#include "regenerate.hpp"
#include "regenerate_stylesheets.hpp"
#include "tessera/compiler/ir/module.hpp"

#include <span>

namespace tessera::compiler::codegen::cli::internal {

// Writes the file the options ask for and reports into `outcome` (exit code 2 for an unwritable
// target, 1 for a library emission that failed). `stylesheets` feeds `--style-coverage`.
void emit_single_output(const Options& options, const ProjectIdentity& identity,
                        const ir::IrModule& module, std::span<const StylesheetSource> stylesheets,
                        Outcome& outcome);

} // namespace tessera::compiler::codegen::cli::internal
