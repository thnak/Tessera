// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_canvas_tsx` runtime test (P18, docs/design/canvas-seam.md
// section 5): it compiles a TSX page holding a `<Canvas id label>` box (plus an event handler
// and an explicitly-aria-labelled second Canvas) through the real front end (parse, analyse,
// lower, generate the ADR-040 base), and writes `CanvasPage.g.hpp` into argv[1]. The runtime
// test compiles that header, registers a canvas::CanvasSurface into the generated box by id,
// paints it in its slot, and checks the accessible name codegen emitted. Exit 1 with the
// first diagnostic on any front-end failure.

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
    "export function CanvasPage() {\n"
    "  const [clicks, setClicks] = useState<int>(0);\n"
    "  return (\n"
    "    <View style={{ width: 400, height: 200 }}>\n"
    "      <Canvas id=\"hero\" label=\"Hero animation\"\n"
    "        style={{ width: 320, aspectRatio: \"16/9\" }}\n"
    "        onClick={() => setClicks(clicks + 1)}\n"
    "        onPointerCancel={() => setClicks(clicks + 1)} />\n"
    "      <Canvas id=\"badge\" aria-label=\"Badge\" label=\"ignored\"\n"
    "        style={{ width: 64, height: 64 }} />\n"
    "      <Text>{clicks}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_canvas_tsx_emit <out-dir>\n";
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
        lowering::ModuleSource{"ui/CanvasPage.tsx", parsed.root.get(), &analyzed, &map}};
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
