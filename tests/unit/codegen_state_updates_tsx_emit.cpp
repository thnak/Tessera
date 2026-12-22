// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_state_updates_tsx` runtime test: compiles the components of
// codegen_state_updates_source.hpp through the real front end and writes their generated bases into
// argv[1].

#include "codegen_state_updates_source.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/jsx/shim_expansion.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

} // namespace

int main(int argc, char** argv) {
    // `--data-driven-template` selects the ADR-149 output, for `codegen_state_updates_tsx_core`.
    const bool data_driven = argc == 3 && std::string_view(argv[2]) == "--data-driven-template";
    if (argc != 2 && !data_driven) {
        tessera::testing::err()
            << "usage: codegen_state_updates_tsx_emit <out-dir> [--data-driven-template]\n";
        return 2;
    }
    const std::string text = kStateUpdatesSource;
    jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return 1;
    }
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/Updates.tsx", parsed.root.get(), &analyzed, &map}};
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
    codegen::CodegenOptions options;
    options.data_driven_template = data_driven;
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt, options);
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    for (const codegen::GeneratedFile& file : *generated) {
        tessera::detail::write_if_changed(std::filesystem::path(argv[1]) / file.path, file.text);
    }
    return 0;
}
