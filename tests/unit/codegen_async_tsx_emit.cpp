// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_async_tsx` runtime test (ADR-104 decision 2, issue #1524): it
// compiles a TSX component with a `useAsyncEffect`, through the real front end (parse, expand,
// analyse, lower, generate the ADR-040 base), and writes `Sequence.g.hpp` into the directory given
// as argv[1]. The runtime test then compiles that header and drives it with a `ManualClock`, a
// `TaskScope` and an `AsyncEffectHost`, which is the only way to prove the generated coroutine is
// valid C++ and does what the TSX said. Exit 1 with the first diagnostic on any front-end failure.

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

// `stage` records how far the sequence got; `pause` is the sleep between steps, so changing it
// re-runs the effect (a new run replaces the old one).
constexpr const char* kSource = "import { useState, useAsyncEffect } from \"tessera\";\n"
                                "export function Sequence() {\n"
                                "  const [stage, setStage] = useState<int>(0);\n"
                                "  const [pause, setPause] = useState<int>(500);\n"
                                "  useAsyncEffect(async () => {\n"
                                "    setStage(1);\n"
                                "    await sleep(pause);\n"
                                "    setStage(2);\n"
                                "    await sleep(pause);\n"
                                "    setStage(3);\n"
                                "  }, [pause]);\n"
                                "  return (\n"
                                "    <View onClick={() => { setPause(1000); }}>\n"
                                "      <Text>{stage}</Text>\n"
                                "    </View>\n"
                                "  );\n"
                                "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_async_tsx_emit <out-dir>\n";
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
    // `useAsyncEffect` becomes the async `useEffect` in this pass, before the analysis.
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
        lowering::ModuleSource{"ui/Sequence.tsx", parsed.root.get(), &analyzed, &map}};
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
