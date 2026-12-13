// SPDX-License-Identifier: MIT
//
// Shared driver of the ADR-103 emit tools (`codegen_record_prop_emit`,
// `codegen_chart_record_emit`): compiles a small TSX project through the real front end (parse,
// hook expansion, analyse, lower, generate) and writes the generated headers into a directory. With
// `--check <golden-dir>` the text is compared with the committed golden; with `--write
// <golden-dir>` the golden is rewritten, so a change to the emitted forms shows in review as a
// golden diff.

#pragma once

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::test::record_prop_emit {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

struct SourceFile {
    std::string path; // project-relative, as the lowering names it
    std::string text;
};

struct Parsed {
    SourceFile file;
    jsx::ModuleParseResult parsed;
    std::unique_ptr<jsx::SourceMap> map;
    std::optional<rules::AnalyzedModule> analyzed;
};

inline std::string read_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// `argv`: `<out-dir> [--check|--write <golden-dir>]`. Returns the process exit code. `after_lower`,
// when set, sees the lowered module before code generation (a non-zero result ends the run): the
// Stage differential test uses it to build the evaluated side from the same IR.
inline int emit_project(std::vector<SourceFile> files, int argc, char** argv,
                        const std::function<int(const ir::IrModule&)>& after_lower = {}) {
    if (argc != 2 && argc != 4) {
        tessera::testing::err() << "usage: <out-dir> [--check|--write <golden-dir>]\n";
        return 2;
    }
    const std::string mode = argc == 4 ? argv[2] : "";
    if (argc == 4 && mode != "--check" && mode != "--write") {
        tessera::testing::err() << "unknown mode " << mode << "\n";
        return 2;
    }
    std::vector<Parsed> parsed_files(files.size());
    std::vector<lowering::ModuleSource> sources;
    sources.reserve(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) {
        Parsed& file = parsed_files[i];
        file.file = std::move(files[i]);
        file.parsed = jsx::parse_module(file.file.text);
        file.map = std::make_unique<jsx::SourceMap>(file.file.text);
        if (!file.parsed.ok()) {
            tessera::testing::err() << file.file.path << " does not parse\n";
            return 1;
        }
        jsx::DiagnosticSink sink(*file.map, jsx::Limits{});
        const jsx::ExpansionMetrics metrics =
            jsx::expand_custom_hooks(*file.parsed.root, *file.map, jsx::FrontEndOptions{}, sink);
        file.analyzed.emplace(rules::analyze_module(*file.parsed.root, *file.map, jsx::Limits{},
                                                    nullptr, &metrics.call_sites));
        if (file.analyzed->has_errors()) {
            tessera::testing::err() << "analysis: " << file.analyzed->diagnostics.front().code
                                    << ": " << file.analyzed->diagnostics.front().message << "\n";
            return 1;
        }
        sources.push_back(lowering::ModuleSource{file.file.path, file.parsed.root.get(),
                                                 &*file.analyzed, file.map.get()});
    }
    lowering::ModuleLoweringResult lowered = lowering::lower_project(sources, "demo");
    if (!lowered) {
        tessera::testing::err() << "lowering: " << lowered.error().front().code << ": "
                                << lowered.error().front().message << "\n";
        return 1;
    }
    ir::IrModule module;
    module.name = lowered->name;
    module.components = std::move(lowered->components);
    module.bindings = std::move(lowered->bindings);
    module.stylesheets = std::move(lowered->stylesheets);
    module.types = std::move(lowered->types);
    module.stores = std::move(lowered->stores);
    if (after_lower) {
        if (const int status = after_lower(module); status != 0) {
            return status;
        }
    }
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    int status = 0;
    for (const codegen::GeneratedFile& file : *generated) {
        std::ofstream out(std::filesystem::path(argv[1]) / file.path, std::ios::binary);
        out << file.text;
        if (mode.empty()) {
            continue;
        }
        const std::filesystem::path golden = std::filesystem::path(argv[3]) / file.path;
        if (mode == "--write") {
            std::filesystem::create_directories(golden.parent_path());
            std::ofstream golden_out(golden, std::ios::binary);
            golden_out << file.text;
            continue;
        }
        if (read_text(golden) != file.text) {
            tessera::testing::err()
                << "golden mismatch: " << golden.string() << " (rerun with --write)\n";
            status = 1;
        }
    }
    return status;
}

} // namespace tessera::test::record_prop_emit
