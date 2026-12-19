// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_overlay` runtime test (ADR-081): it compiles a TSX file with a
// declarative `<Overlay>` (open state, a trigger ref as the anchor, onDismiss, content with its own
// state-driven text and handler) through the real front end (parse, analyse, lower, generate) and
// writes the generated base (`Menu.g.hpp`) into the directory given as argv[1]. The runtime test
// mounts it over a real OverlayHost. Exit 1 with the first diagnostic on any front-end failure.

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
    "export function Menu() {\n"
    "  const [open, setOpen] = useState<bool>(false);\n"
    "  const [picked, setPicked] = useState<string>(\"none\");\n"
    "  const trigger = useRef<Button>(null);\n"
    "  return (\n"
    "    <View>\n"
    "      <Button ref={trigger} onClick={() => setOpen(true)}><Text>Open</Text></Button>\n"
    "      <Text>{`picked=${picked}`}</Text>\n"
    "      <Overlay open={open} anchor={trigger} layer=\"overlay\" side=\"bottom\" "
    "align=\"start\"\n"
    "               gap={4} focus=\"content\" id=\"menu\" onDismiss={() => setOpen(false)}>\n"
    "        <View>\n"
    "          <Button onClick={() => setPicked(\"a\")}><Text>Pick A</Text></Button>\n"
    "          <Text>{`inside=${picked}`}</Text>\n"
    "        </View>\n"
    "      </Overlay>\n"
    "      <Text>after</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_overlay_emit <out-dir>\n";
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
                << "shim: " << diagnostic.code << ": " << diagnostic.message << "\n";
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
        lowering::ModuleSource{"ui/Menu.tsx", parsed.root.get(), &analyzed, &map}};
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
