// SPDX-License-Identifier: MIT
//
// Build-time emitter of the `codegen_media_tsx_runtime_tests` fixture (#1301): compiles a TSX
// module with a controlled `Video`, an `AudioPlayer` in a nested component and a conditional
// `<video>` through the real front end and writes the generated bases into argv[1]. A second
// argument `--data-driven-template` selects the ADR-149 output, for `codegen_media_tsx_core`.

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/jsx/hook_expansion.hpp"
#include "tessera/compiler/jsx/parser.hpp"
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

constexpr const char* kSource =
    "export function MediaClip({ label }: { label: string }) {\n"
    "  return <AudioPlayer src=\"song.mp3\" label={label} />;\n"
    "}\n"
    "export function MediaProbe() {\n"
    "  const [playing, setPlaying] = useState<bool>(false);\n"
    "  const [at, setAt] = useState<double>(0.0);\n"
    "  const [ended, setEnded] = useState(0);\n"
    "  const [problem, setProblem] = useState<string>(\"\");\n"
    "  const [clip, setClip] = useState<string>(\"movie\");\n"
    "  const [extra, setExtra] = useState<bool>(false);\n"
    "  return (\n"
    "    <View className=\"root\">\n"
    "      <Video src={clip + \".mp4\"} label=\"Trailer\" className=\"movie\" fit=\"cover\"\n"
    "        poster=\"poster.png\" playing={playing} position={at} volume={0.5}\n"
    "        onPlayingChange={(e) => setPlaying(e.playing)}\n"
    "        onTimeUpdate={(e) => setAt(e.position)}\n"
    "        onEnded={() => setEnded(ended + 1)}\n"
    "        onError={(e) => setProblem(e.code)} />\n"
    "      <MediaClip label=\"Song\" />\n"
    "      {extra && <video autoplay muted><source src=\"loop.webm\" type=\"video/webm\" />\n"
    "        <source src=\"loop.mp4\" type=\"video/mp4\" /></video>}\n"
    "      <Button label=\"Play\" onClick={() => setPlaying(true)} />\n"
    "      <Button label=\"Extra\" onClick={() => setExtra(!extra)} />\n"
    "      <Button label=\"Break\" onClick={() => setClip(\"missing\")} />\n"
    "      <Text>{problem}</Text>\n"
    "      <Text>{ended}</Text>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

} // namespace

int main(int argc, char** argv) {
    const bool data_driven = argc == 3 && std::string_view(argv[2]) == "--data-driven-template";
    if (argc != 2 && !data_driven) {
        tessera::testing::err()
            << "usage: codegen_media_tsx_emit <out-dir> [--data-driven-template]\n";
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
        lowering::ModuleSource{"ui/MediaProbe.tsx", parsed.root.get(), &analyzed, &map}};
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
