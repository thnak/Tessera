// SPDX-License-Identifier: MIT
//
// Phases of the codegen CLI run (regenerate.cpp): source diagnostics, identity assignment and IR
// validation, and writing the generated files. Split out of regenerate.cpp, which is at its size
// limit.

#pragma once

#include "project_identity.hpp"
#include "regenerate.hpp"
#include "regenerate_source_file.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/jsx/parser.hpp"

#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {

// Reports a front-end, rules or lowering diagnostic: the printed text is unchanged, and the record
// carries the code and span the pipeline already had (docs/specs/compiler-diagnostics-v1.md).
void report_diagnostic(Outcome& outcome, std::string_view path, const jsx::Diagnostic& diagnostic);

// Reports the first parse, expansion or analysis problem of the sources; false when the run stops
// (`outcome.exit_code` is set).
bool check_sources(const std::vector<std::unique_ptr<detail::SourceFile>>& sources,
                   Outcome& outcome);

// Assigns ids (library salt for `--emit-library-cpp`, the project salt otherwise) and validates the
// IR; false when the run stops (`outcome.exit_code` is set).
bool assign_and_validate(ir::IrModule& module, const ProjectIdentity& identity,
                         const Options& options, Outcome& outcome);

// Writes (or checks, or dry-runs) the generated files and the developer files into the output
// directory, reporting into `outcome`.
void write_generated_files(const Options& options, const ProjectIdentity& identity,
                           const ir::IrModule& module, std::span<const GeneratedFile> files,
                           Outcome& outcome);

} // namespace tessera::compiler::codegen::cli::internal
