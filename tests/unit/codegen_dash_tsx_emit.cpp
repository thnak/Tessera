// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_dash_tsx` runtime test: it compiles a route drawn from state
// (dynamic `strokeDasharray`/`strokeDashoffset` and `pathLength`) through the real front end and
// writes `RoutePage.g.hpp` into argv[1]. Exit 1 with the first diagnostic on any failure.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/node_lowering.hpp"
#include "tessera/compiler/rules/analyze.hpp"
#include "tessera/detail/write_if_changed.hpp"
#include "tessera/testing/err_stream.hpp"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace jsx = tessera::compiler::jsx;
namespace lowering = tessera::compiler::lowering;
namespace rules = tessera::compiler::rules;

constexpr const char* kSource =
    "import { useState } from \"tessera\";\n"
    "export function RoutePage() {\n"
    "  const [progress, setProgress] = useState<float>(0);\n"
    "  const [legs, setLegs] = useState<float[]>([1, 2]);\n"
    "  return (\n"
    "    <View className=\"page\" onClick={() => setProgress(1)}>\n"
    "      <svg className=\"map\" viewBox=\"0 0 100 100\" width={100} height={100}>\n"
    "        <path className=\"route\" d=\"M0 50 L50 50\" pathLength={1} stroke=\"#ff0000\"\n"
    "          fill=\"none\" strokeDasharray={1} strokeDashoffset={1 - progress} />\n"
    "      </svg>\n"
    "      <Path className=\"fixed\" d=\"M0 0 L10 0\" viewBox=\"0 0 10 10\" stroke=\"#00ff00\"\n"
    "        strokeDasharray={`${progress * 10} 100`} strokeDashoffset={progress}\n"
    "        style={{ width: 10, height: 10 }} />\n"
    "      {legs.map((leg) => (\n"
    "        <Path key={leg} d=\"M0 0 L20 0\" viewBox=\"0 0 20 20\" stroke=\"#0000ff\"\n"
    "          pathLength={1} strokeDasharray={1} strokeDashoffset={progress + leg}\n"
    "          style={{ width: 20, height: 20 }} />\n"
    "      ))}\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_dash_tsx_emit <out-dir>\n";
        return 2;
    }
    const std::string text = kSource;
    const jsx::ModuleParseResult parsed = jsx::parse_module(text);
    const jsx::SourceMap map(text);
    jsx::DiagnosticSink sink(map, jsx::Limits{});
    if (!parsed.ok()) {
        tessera::testing::err() << "the fixture does not parse\n";
        return 1;
    }
    const jsx::ExpansionMetrics metrics =
        jsx::expand_custom_hooks(*parsed.root, map, jsx::FrontEndOptions{}, sink);
    for (const jsx::Diagnostic& diagnostic : sink.diagnostics()) {
        if (diagnostic.severity == jsx::Severity::Error) {
            tessera::testing::err()
                << "expansion: " << diagnostic.code << ": " << diagnostic.message << "\n";
            return 1;
        }
    }
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/RoutePage.tsx", parsed.root.get(), &analyzed, &map}};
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
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    for (const codegen::GeneratedFile& file : *generated) {
        tessera::detail::write_if_changed(std::filesystem::path(argv[1]) / file.path, file.text);
    }
    return 0;
}
