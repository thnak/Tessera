// SPDX-License-Identifier: MIT

// One source file of a codegen run: its text, its parse, its source map and its analysis.
//
// Extracted from `regenerate.cpp` with the pure text helpers: the file is over the 500-line hard
// limit with a recorded 668-line baseline, and this struct is a data holder that depends on no part
// of the driver's state, so declaring it costs nothing.

#pragma once

#include "project_identity.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/compiler/services/manifest_types.hpp"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace tessera::compiler::codegen::cli::detail {

// One source file of a codegen run: its text, its parse, its source map and its analysis.
//
// Defined in `regenerate_source_file.cpp`: the constructor parses and analyses the text, so
// inlining it here would put the front end in every translation unit that reads a file.
struct SourceFile {
    SourceFile(std::string file_path, std::string file_text, const jsx::Limits& limits = {},
               const jsx::FrontEndOptions& options = {},
               const services::ServicesManifest* services = nullptr, bool defer_front_end = false);

    // Runs the expansion and the analysis a deferred construction skipped (issue #1113): a file
    // that imports a store needs the declaring file expanded and bound first, so the driver
    // parses every file, binds the imports, then finishes them in dependency order.
    void finish(const jsx::Limits& limits, const jsx::FrontEndOptions& options,
                const services::ServicesManifest* services);
    // Parses the text again with the value namespaces the file imports (#1034). Only before
    // finish().
    void reparse(const jsx::Limits& limits, const jsx::FrontEndOptions& options);
    [[nodiscard]] bool finished() const noexcept {
        return finished_;
    }

    SourceFile(const SourceFile&) = delete;
    SourceFile& operator=(const SourceFile&) = delete;

    [[nodiscard]] bool parses() const;
    [[nodiscard]] lowering::ModuleSource module_source() const;

    std::string path;
    std::string text;
    jsx::ModuleParseResult parsed;
    jsx::SourceMap map;
    // The custom-hook expansion's diagnostics and its call-site map (spike #659). Declared before
    // `analyzed` so it outlives the analysis, which borrows nothing from it but is reported after
    // it: a diagnostic the rules raise inside an expanded hook body needs the map to name the call
    // site (docs/specs/custom-hooks-v1.md section 8).
    std::unique_ptr<jsx::DiagnosticSink> expansion_sink;
    jsx::ExpansionMetrics expansion;
    rules::AnalyzedModule analyzed;

private:
    bool finished_ = false;
};

// The import-chain depth budget of finish_sources() (issue #1520). The walk follows a chain at most
// this many links deep and reports the file that crossed it rather than recursing until the stack
// overflows.
inline constexpr std::size_t kMaxImportChainDepth = 256;

// Finishes deferred files in import order (issue #1113): for each file, the files it imports are
// finished first and the stores they declare are bound to its imports, then its own expansion and
// analysis run. Import paths resolve as the driver's import closure does (`import_target`). An
// import cycle is left to the lowering's cycle diagnostic.
//
// The walk follows an import chain at most `kMaxImportChainDepth` deep (issue #1520). A deeper
// chain stops there and leaves a `TESSERA_CG_IMPORT_CHAIN_TOO_DEEP` error on the file at the depth
// that exceeded the budget, so the driver's existing analysis-diagnostic loop reports it instead of
// the walk recursing until the stack overflows. The bool is informational (false once the budget
// was crossed); the failure reaches the run through that diagnostic, not a new driver path.
bool finish_sources(std::span<const std::unique_ptr<SourceFile>> sources,
                    const internal::ProjectIdentity& identity, const jsx::FrontEndOptions& options,
                    const services::ServicesManifest* services);

} // namespace tessera::compiler::codegen::cli::detail
