// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_clock_tsx` runtime test (issue #1611): it compiles the library
// `Timer` and `Timestamp` (packages/tessera-ui, with the components Timestamp imports) through the
// real front end (shim, analyse, lower, generate the ADR-040 base) and writes each generated base
// plus its scaffolded developer class into argv[2]. The runtime test mounts them against a
// `TimerHost` on a `ManualClock`, which is the only way to prove the `useNow` clock is valid C++
// that ticks, pauses and stops on unmount. Exit 1 with the first diagnostic on any failure.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

constexpr const char* kFiles[] = {"Timer.tsx",      "Timestamp.tsx", "HoverCard.tsx",
                                  "CopyButton.tsx", "Icon.tsx",      "icons/IconGlyph.tsx"};

// One parsed, shimmed and analysed file. Held by pointer so the addresses the lowering keeps stay
// put.
struct File {
    std::string path;
    std::string text;
    jsx::ModuleParseResult parsed;
    std::unique_ptr<jsx::SourceMap> map;
    std::unique_ptr<jsx::DiagnosticSink> sink;
    jsx::ExpansionMetrics metrics;
    rules::AnalyzedModule analyzed;
};

bool load(const std::filesystem::path& root, const char* relative, File& file) {
    std::ifstream in(root / relative, std::ios::binary);
    file.text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    file.path = std::string("packages/tessera-ui/") + relative;
    file.parsed = jsx::parse_module(file.text);
    if (file.text.empty() || !file.parsed.ok()) {
        tessera::testing::err() << relative << " does not parse\n";
        return false;
    }
    file.map = std::make_unique<jsx::SourceMap>(file.text);
    file.sink = std::make_unique<jsx::DiagnosticSink>(*file.map, jsx::Limits{});
    file.metrics =
        jsx::expand_custom_hooks(*file.parsed.root, *file.map, jsx::FrontEndOptions{}, *file.sink);
    for (const jsx::Diagnostic& diagnostic : file.sink->diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            tessera::testing::err()
                << relative << ": " << diagnostic.code << ": " << diagnostic.message << "\n";
            return false;
        }
    }
    file.analyzed = rules::analyze_module(*file.parsed.root, *file.map, jsx::Limits{}, nullptr,
                                          &file.metrics.call_sites);
    if (file.analyzed.has_errors()) {
        tessera::testing::err() << relative << ": " << file.analyzed.diagnostics.front().code
                                << ": " << file.analyzed.diagnostics.front().message << "\n";
        return false;
    }
    return true;
}

bool write_all(const codegen::CodegenResult& files, const std::filesystem::path& out,
               bool headers_only) {
    if (!files) {
        tessera::testing::err() << "codegen: " << files.error().front() << "\n";
        return false;
    }
    for (const codegen::GeneratedFile& file : *files) {
        if (headers_only && !file.path.ends_with(".hpp")) {
            continue;
        }
        tessera::detail::write_if_changed(out / file.path, file.text);
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        tessera::testing::err() << "usage: codegen_clock_tsx_emit <tessera-ui-dir> <out-dir>\n";
        return 2;
    }
    std::vector<std::unique_ptr<File>> files;
    std::vector<lowering::ModuleSource> sources;
    for (const char* relative : kFiles) {
        files.push_back(std::make_unique<File>());
        File& file = *files.back();
        if (!load(argv[1], relative, file)) {
            return 1;
        }
        sources.push_back(lowering::ModuleSource{file.path, file.parsed.root.get(), &file.analyzed,
                                                 file.map.get()});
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
    const std::filesystem::path out(argv[2]);
    // Inline-only components: the scaffolded developer class is header-only and complete.
    if (!write_all(codegen::generate(module, {}, std::nullopt), out, false) ||
        !write_all(codegen::scaffold(module), out, true)) {
        return 1;
    }
    return 0;
}
