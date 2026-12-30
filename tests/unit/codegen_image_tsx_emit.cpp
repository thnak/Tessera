// SPDX-License-Identifier: MIT
//
// Build-time tool of the `codegen_image_tsx` runtime test (#1299): it compiles a TSX file whose
// `<img srcSet sizes>` goes through the real front end (parse, shim pass, analyse -> which runs the
// lowercase-tag alias rewrite, lower, generate) and writes `ImageTsxGallery.g.hpp` into the
// directory given as argv[1]. The runtime test compiles that generated header and paints it, so a
// codegen emitter that produces C++ the interface does not accept (the bug the `media` field added:
// #1339's positional initializer no longer compiled) fails the build here rather than passing a
// string match. Exit 1 with the first diagnostic on any front-end failure.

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

// A lowercase `<img>` with a `w` `srcSet` and `sizes`: the alias rewrite folds it onto `Image`
// (html-aliases.md section 3.4), and `sizes` reaches `Image`'s `sources.sizes`.
constexpr const char* kSource =
    "export function ImageTsxGallery() {\n"
    "  return (\n"
    "    <View className=\"root\">\n"
    "      <img\n"
    "        srcSet=\"assets/scenes/a.png 400w, assets/scenes/b.png 800w\"\n"
    "        sizes=\"(min-width: 800px) 50vw, 100vw\"\n"
    "        alt=\"Checker\"\n"
    "      />\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    // The load-outcome events (#1358, ADR-098): one typed `onLoad` and one parameterless
    // `onError`, both inline handlers storing state. The generated component wires a tracker per
    // node and dispatches the recorded report from flush_update(); the runtime test drives the
    // tracker through the node's borrowed `load_observer`. The root's className reads both cells:
    // the dead-hooks pass (#1559) drops write-only state, and the test reads them by snapshot
    // index.
    "export function ImageLoadProbe() {\n"
    "  const [loaded, setLoaded] = useState<int>(-1);\n"
    "  const [failed, setFailed] = useState<bool>(false);\n"
    "  return (\n"
    "    <View className={failed ? \"root failed\" : loaded >= 0 ? \"root loaded\" : \"root\"}>\n"
    "      <Image src=\"assets/scenes/a.png\" alt=\"A\" onLoad={(e) => setLoaded(e.index)} />\n"
    "      <Image src=\"assets/scenes/missing.png\" alt=\"B\" onError={() => setFailed(true)} />\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    // Network images (#1300): a literal https src (eager, with a colour placeholder) and a dynamic
    // src from state (lazy). The first image's onLoad swaps the URL, so the runtime test drives a
    // dynamic src change through the generated apply_state.
    "export function NetworkImageProbe() {\n"
    "  const [url, setUrl] = useState<string>(\"https://img.example/a.png\");\n"
    "  return (\n"
    "    <View className=\"root\">\n"
    "      <Image src=\"https://img.example/hero.png\" alt=\"Hero\" placeholder=\"#336699\"\n"
    "        onLoad={() => setUrl(\"https://img.example/b.png\")} />\n"
    "      <Image src={url} alt=\"Dynamic\" loading=\"lazy\" placeholder=\"assets/blur.png\" />\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    // A list template's `src` reads the loop record (V-36).
    "export function ImageListProbe({ cards }: { cards: Card[] }) {\n"
    "  return (\n"
    "    <View className=\"root\">\n"
    "      {cards.map((card) => <img key={card.id} src={card.photo} alt=\"\" />)}\n"
    "    </View>\n"
    "  );\n"
    "}\n"
    "export type Card = { id: int; photo: string; };\n";

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        tessera::testing::err() << "usage: codegen_image_tsx_emit <out-dir>\n";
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
        lowering::ModuleSource{"ui/ImageTsxGallery.tsx", parsed.root.get(), &analyzed, &map}};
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
