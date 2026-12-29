// SPDX-License-Identifier: MIT
//
// Build-time emitter of the `codegen_lottie_tsx_runtime_tests` fixture (#1323): compiles a TSX
// module with a controlled `<Lottie>`, an autoplaying one in a nested component, a conditional one
// and one whose document is missing, through the real front end, into argv[1].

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
    "export function LottieLoop({ label }: { label: string }) {\n"
    "  return <Lottie src=\"square.lottie.json\" label={label} autoPlay loop speed={2}\n"
    "    segmentStart={0} segmentEnd={30} />;\n"
    "}\n"
    "export function LottieProbe() {\n"
    "  const [playing, setPlaying] = useState<bool>(false);\n"
    "  const [done, setDone] = useState(0);\n"
    "  const [failed, setFailed] = useState(0);\n"
    "  const [extra, setExtra] = useState<bool>(false);\n"
    "  return (\n"
    "    <View className=\"root\">\n"
    "      <Lottie src=\"square.lottie.json\" label=\"Once\" playing={playing}\n"
    "        onComplete={() => setDone(done + 1)} />\n"
    "      {extra && <LottieLoop label=\"Forever\" />}\n"
    "      <Lottie src=\"absent.lottie.json\" onError={() => setFailed(failed + 1)} />\n"
    "      <Button label=\"Play\" onClick={() => setPlaying(true)} />\n"
    "      <Button label=\"Pause\" onClick={() => setPlaying(false)} />\n"
    "      <Button label=\"Extra\" onClick={() => setExtra(!extra)} />\n"
    "      <Text>{done}</Text>\n"
    "      <Text>{failed}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_lottie_tsx_emit <out-dir>\n";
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
    const rules::AnalyzedModule analyzed =
        rules::analyze_module(*parsed.root, map, jsx::Limits{}, nullptr, &metrics.call_sites);
    if (analyzed.has_errors()) {
        tessera::testing::err() << "analysis: " << analyzed.diagnostics.front().code << ": "
                                << analyzed.diagnostics.front().message << "\n";
        return 1;
    }
    const std::vector<lowering::ModuleSource> sources{
        lowering::ModuleSource{"ui/LottieProbe.tsx", parsed.root.get(), &analyzed, &map}};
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
    const codegen::CodegenResult generated = codegen::generate(module);
    if (!generated) {
        tessera::testing::err() << "codegen: " << generated.error().front() << "\n";
        return 1;
    }
    for (const codegen::GeneratedFile& file : *generated) {
        tessera::detail::write_if_changed(std::filesystem::path(argv[1]) / file.path, file.text);
    }
    return 0;
}
